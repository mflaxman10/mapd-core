#include "QueryRenderer/Projections/Projection.h"

#include "GfxDriver/Math/Matrix2d.h"
#include "GfxDriver/Pipeline/BufferLayoutManager.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/Projections/Mercator/MercatorPolicy.h"
#include "QueryRenderer/Projections/Utils.h"

#ifdef HAVE_CUDA
#include <thrust/device_ptr.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

void Projection::updateShaderFunction(
    gfx::ShaderManager::Builder& builder,
    const std::string& func_name,
    const std::string& func_type,
    const ProjectionShaderShPtr& projection_shader_src) {
  // TODO(scb): add subcomponents to the Builder
  auto func_declaration =
      projection_shader_src->getFunctionDeclaration(func_name, func_type);
  auto func_body = projection_shader_src->getFunctionBody();

  auto func = func_declaration + "{\n" + func_body + "}";
  boost::replace_all(func, builder.makeTag("inTType"), func_type);

  builder.replaceFunctionDefinition(func_name, func, false);
}

bool MercatorProjection::updateFromJSONObj(const JSONLocation& json_loc) {
  const auto prev_path = this->json_path_;
  this->json_path_ = json_loc.getPathRef();
  if (!this->ctx_.isJSONCacheUpToDate(prev_path, json_loc)) {
    const auto bounds_loc = json_loc.getMember(JSONSchema_v1::Projections::kBoundsProp);
    if (bounds_loc.isValid()) {
      auto get_item_loc = [](const JSONLocation& array_loc, const size_t idx) {
        const auto item_loc = array_loc[idx];
        RUNTIME_EX_ASSERT(
            item_loc.isNumber(),
            RapidJSONUtils::createJsonParseError(item_loc, "Element must be a number."));
        return item_loc;
      };

      auto get_bounds = [get_item_loc](const JSONLocation& array_loc) {
        RUNTIME_EX_ASSERT(
            array_loc.isArray(),
            RapidJSONUtils::createJsonParseError(
                array_loc,
                "members of the \"" +
                    std::string(JSONSchema_v1::Projections::kBoundsProp) +
                    "\" property for mercator projections must contain arrays."));

        RUNTIME_EX_ASSERT(
            array_loc.size() == 2,
            RapidJSONUtils::createJsonParseError(
                array_loc,
                "Coordinate array must be of size 2 and each element must be a number."));

        return std::array<double, 2>({get_item_loc(array_loc, 0).getDouble(),
                                      get_item_loc(array_loc, 1).getDouble()});
      };

      RUNTIME_EX_ASSERT(
          bounds_loc.isObject(),
          RapidJSONUtils::createJsonParseError(
              bounds_loc,
              "The \"" + std::string(JSONSchema_v1::Projections::kBoundsProp) +
                  "\" property for mercator projections must be an object."));

      const auto x_loc = bounds_loc.getMember(JSONSchema_v1::Projections::kXProp);
      if (x_loc.isValid()) {
        x_bounds_ = get_bounds(x_loc);
      }

      const auto y_loc = bounds_loc.getMember(JSONSchema_v1::Projections::kYProp);
      if (y_loc.isValid()) {
        y_bounds_ = get_bounds(y_loc);
      }
    }
    return true;
  } else {
    return false;
  }
}

void MercatorProjection::applyProjectionTransformToData(
    const QueryDataTableShPtr data,
    Data_Namespace::DataMgr& data_mgr,
    const GlobalRenderContext& global_ctx,
    const std::vector<BaseMark::CoordAttrInfo2d>& coord_prop_info) const {
#ifdef HAVE_CUDA
  if (!data->hasData() || !coord_prop_info.size()) {
    // early out
    // TODO(croot): what about if a user puts in a uniform for x/y?
    // For example:
    //
    //   {
    //     ...,
    //     "projections": [
    //       {
    //         "type": "mercator",
    //         "name": "merc",
    //         ...
    //       }
    //     ],
    //     "marks": [
    //       {
    //         "type": "point",
    //         ...
    //         "properties": {
    //           "x": 0,
    //           "y": 0,
    //           ...
    //         },
    //         "transform": {
    //           "projection": "merc"
    //         }
    //       }
    //     ]
    //   }
    //
    // Should we properly handle this case? If so, how do we apply? If we use uniform
    // buffers (see: https://github.com/omnisci/mapd-core-internal/issues/2780), then we
    // can continue to use the code below as long as getDataLayoutForAttribute() works
    // with uniform buffers too
    return;
  }

  auto cuda_mgr_ptr = data_mgr.getCudaMgr();
  LayoutAttrInfoSet inputs;
  std::unordered_map<std::string, std::string> xy_map;

  for (const auto& coord_prop : coord_prop_info) {
    // NOTE: it is assumed here that the x/y attrs for each coordinate exist in the same
    // buffer
    const auto x_col = coord_prop.getXAttr();
    const auto y_col = coord_prop.getYAttr();

    if (x_col && y_col) {
      const auto& x_attr = *x_col;
      const auto& y_attr = *y_col;
      auto query_data_layout = getDataLayoutForAttribute(data, x_attr);
      CHECK(query_data_layout == getDataLayoutForAttribute(data, y_attr));
      if (query_data_layout) {
        query_data_layout->setSpatialProjection(ProjectionType::kMercator);
        if (!query_data_layout->hasSpatialProjectionForAttr(x_attr)) {
          query_data_layout->setSpatialProjectionForAttr(x_attr, true);
          const auto gl_layout = data->getAttributeGLDataLayout(x_attr);
          inputs.emplace(
              x_attr, query_data_layout->getAttrSQLTypeInfoRef(x_attr), gl_layout);
          xy_map.insert({x_attr, y_attr});
        }
      }
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          ctx_.getRenderSession(),
          coord_prop.x_prop->getJsonPath(),
          "Applying projections to mark coordinate properties \"" +
              coord_prop.x_prop->getName() + "\" (" +
              RapidJSONUtils::getPointerPath(coord_prop.x_prop->getJsonPath()) +
              ") and \"" + coord_prop.y_prop->getName() + "\" (" +
              RapidJSONUtils::getPointerPath(coord_prop.y_prop->getJsonPath()) +
              ") is not currently supported for non data referenced properties."));
    }
  }

  if (inputs.size()) {
    InteropBufferMgr buffer_interop_handler(cuda_mgr_ptr, global_ctx);
    auto all_input_info = buffer_interop_handler.getThrustBuffersForAttrs(data, inputs);

    auto per_gpu_work = [&data_mgr, cuda_mgr_ptr](const auto& gpu_item,
                                                  const auto& data_layout,
                                                  const auto& x_attr_name,
                                                  const auto& y_attr_name) {
      cuda_mgr_ptr->setContext(gpu_item.first);
      DataMgrThrustContext thrust_context(ThrustAllocator(&data_mgr, gpu_item.first));

      // making a copy of the interop buffer info here in order to do in-place
      // size/offsets.
      auto interop_buffer_info = gpu_item.second;
      const auto offset =
          gpu_item.second.layout_buffer->getLayoutManager().getOffsetBytes(data_layout);
      const auto bytestouse =
          gpu_item.second.layout_buffer->getLayoutManager().getNumUsedBytes(data_layout);
      interop_buffer_info.mapped_buffer_descriptor.handle += offset;
      interop_buffer_info.mapped_buffer_descriptor.num_bytes = bytestouse;
      Projection::applyProjectionTransform(thrust_context,
                                           interop_buffer_info,
                                           data_layout,
                                           x_attr_name,
                                           y_attr_name,
                                           MercatorTransformationPolicy());
    };
    for (auto& input_info : all_input_info) {
      if (input_info.buffer_data_map.size()) {
        if (input_info.buffer_data_map.size() == 1) {
          per_gpu_work(*(input_info.buffer_data_map.begin()),
                       input_info.buffer_layout,
                       input_info.attr_name,
                       xy_map.at(input_info.attr_name));
        } else {
          std::vector<std::future<void>> threads;
          for (auto& item : input_info.buffer_data_map) {
            threads.push_back(std::async(std::launch::async,
                                         per_gpu_work,
                                         item,
                                         input_info.buffer_layout,
                                         input_info.attr_name,
                                         xy_map.at(input_info.attr_name)));
          }
          for (auto& child : threads) {
            child.get();
          }
        }
      }
    }
  }
#else
  CHECK(false);
#endif  // HAVE_CUDA
}

ProjectionShaderShPtrPair MercatorProjection::getShaderSrc() {
  CHECK(x_projection_shader_);
  CHECK(y_projection_shader_);
  return {x_projection_shader_, y_projection_shader_};
}

void MercatorProjection::setUniformAttributes(gfx::Material& active_material) {
#ifdef HAVE_CUDA
  auto x_min_bounds = MercatorTransformationPolicy::transformX(x_bounds_[0]);
  auto x_max_bounds = MercatorTransformationPolicy::transformX(x_bounds_[1]);
  double x_scale = 1.0 / (x_max_bounds - x_min_bounds);

  auto y_min_bounds = MercatorTransformationPolicy::transformY(y_bounds_[0]);
  auto y_max_bounds = MercatorTransformationPolicy::transformY(y_bounds_[1]);
  double y_scale = 1.0 / (y_max_bounds - y_min_bounds);

  gfx::Math::Matrix2d<double> view_proj_matrix(
      {x_scale, 0, 0, y_scale, -1.0 * x_min_bounds, -1.0 * y_min_bounds});
#else
  // TODO(adb): If we don't have CUDA available, the projection will throw an error during
  // the transform step. Therefore, we can just set an empty matrix uniform when building
  // up the shaders.
  gfx::Math::Matrix2d<double> view_proj_matrix({0, 0, 0, 0, 0, 0});
#endif  // HAVE_CUDA
  active_material.setUniformAttribute("uProjectionViewProjMatrix",
                                      view_proj_matrix.getDataArrayRef());
}

void MercatorProjection::initShaderSource() {
  x_projection_shader_ = std::make_shared<ProjectionShader>("x");

  x_projection_shader_->addUniform("dmat3x2", "uProjectionViewProjMatrix");
  x_projection_shader_->addFunctionArgument("<inTType>", "x");
  x_projection_shader_->setFunctionBody(R"glsl(
    return <inTType>( (double(x) + uProjectionViewProjMatrix[2][0]) * uProjectionViewProjMatrix[0][0] * double(viewport.width) );
)glsl");

  y_projection_shader_ = std::make_shared<ProjectionShader>("y");

  y_projection_shader_->addFunctionArgument("<inTType>", "y");
  y_projection_shader_->setFunctionBody(R"glsl(
    return <inTType>( (double(y) + uProjectionViewProjMatrix[2][1]) * uProjectionViewProjMatrix[1][1] * double(viewport.height) );
)glsl");
}

}  // namespace QueryRenderer
