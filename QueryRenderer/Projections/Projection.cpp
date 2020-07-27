#include "Projection.h"
#include <GfxDriver/Math/Matrix2d.h>
#include "../Data/Utils.h"
#include "../Utils/CudaUtils.h"
#include "Utils.h"

#include "Mercator/MercatorPolicy.h"

#include <GfxDriver/Pipeline/BufferLayoutManager.h>

#ifdef HAVE_CUDA
#include <thrust/device_ptr.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

void Projection::updateShaderFunction(
    ::GfxDriver::ShaderManager::Builder& builder,
    const std::string& funcName,
    const std::string& funcType,
    const ProjectionShaderShPtr& projectionShaderSrcPtr) {
  // TODO(scb): add subcomponents to the Builder
  auto funcDeclaration =
      projectionShaderSrcPtr->getFunctionDeclaration(funcName, funcType);
  auto funcBody = projectionShaderSrcPtr->getFunctionBody();

  auto func = funcDeclaration + "{\n" + funcBody + "}";
  boost::replace_all(func, builder.makeTag("inTType"), funcType);

  builder.replaceFunctionDefinition(funcName, func, false);
}

bool MercatorProjection::updateFromJSONObj(const JSONLocation& json_loc) {
  const auto prev_path = this->_jsonPath;
  this->_jsonPath = json_loc.getPathRef();
  if (!this->_ctx.isJSONCacheUpToDate(prev_path, json_loc)) {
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
        _xbounds = get_bounds(x_loc);
      }

      const auto y_loc = bounds_loc.getMember(JSONSchema_v1::Projections::kYProp);
      if (y_loc.isValid()) {
        _ybounds = get_bounds(y_loc);
      }
    }
    return true;
  } else {
    return false;
  }
}

void MercatorProjection::applyProjectionTransformToData(
    const QueryDataTableShPtr data_ptr,
    Data_Namespace::DataMgr& data_mgr,
    const GlobalRenderContext& globalContext,
    const std::vector<BaseMark::CoordAttrInfo2d>& coord_prop_info) const {
#ifdef HAVE_CUDA
  if (!data_ptr->hasData() || !coord_prop_info.size()) {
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
  ThrustInteropBufferMgr::LayoutAttrInfoSet inputs;
  std::unordered_map<std::string, std::string> xy_map;

  for (const auto& coord_prop : coord_prop_info) {
    // NOTE: it is assumed here that the x/y attrs for each coordinate exist in the same
    // buffer
    const auto x_col = coord_prop.getXAttr();
    const auto y_col = coord_prop.getYAttr();

    if (x_col && y_col) {
      const auto& x_attr = *x_col;
      const auto& y_attr = *y_col;
      auto query_data_layout = getDataLayoutForAttribute(data_ptr, x_attr);
      CHECK(query_data_layout == getDataLayoutForAttribute(data_ptr, y_attr));
      if (query_data_layout) {
        query_data_layout->setSpatialProjection(ProjectionType::MERCATOR);
        if (!query_data_layout->hasSpatialProjectionForAttr(x_attr)) {
          query_data_layout->setSpatialProjectionForAttr(x_attr, true);
          const auto gl_layout = data_ptr->getAttributeGLDataLayout(x_attr);
          inputs.emplace(
              x_attr, query_data_layout->getAttrSQLTypeInfoRef(x_attr), gl_layout);
          xy_map.insert({x_attr, y_attr});
        }
      }
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          _ctx.getRenderSession(),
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
    ThrustInteropBufferMgr buffer_interop_handler(cuda_mgr_ptr, globalContext);
    auto all_input_info =
        buffer_interop_handler.getThrustBuffersForAttrs(data_ptr, inputs);

    auto perGpuWork = [&data_mgr, cuda_mgr_ptr](const auto& gpu_item,
                                                const auto& data_layout,
                                                const auto& x_attr_name,
                                                const auto& y_attr_name) {
      cuda_mgr_ptr->setContext(gpu_item.first);
      DataMgrThrustContext thrust_context(ThrustAllocator(&data_mgr, gpu_item.first));
      const auto offset =
          gpu_item.second.layout_buffer->getLayoutManager().getOffsetBytes(data_layout);
      const auto bytestouse =
          gpu_item.second.layout_buffer->getLayoutManager().getNumUsedBytes(data_layout);
      Projection::applyProjectionTransform(
          thrust_context,
#ifdef HAVE_CUDA
          reinterpret_cast<int8_t*>(
              ::thrust::raw_pointer_cast(gpu_item.second.thrust_data_ptr + offset)),
#else
          nullptr,
#endif  // HAVE_CUDA
          bytestouse,
          data_layout,
          x_attr_name,
          y_attr_name,
          gpu_item.second.invalid_key.get(),
          MercatorTransformationPolicy());
    };
    for (auto& input_info : all_input_info) {
      if (input_info.buffer_data_map.size()) {
        if (input_info.buffer_data_map.size() == 1) {
          perGpuWork(*(input_info.buffer_data_map.begin()),
                     input_info.buffer_layout,
                     input_info.attr_name,
                     xy_map.at(input_info.attr_name));
        } else {
          std::vector<std::future<void>> threads;
          for (auto& item : input_info.buffer_data_map) {
            threads.push_back(std::async(std::launch::async,
                                         perGpuWork,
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
  CHECK(xProjectionShaderPtr);
  CHECK(yProjectionShaderPtr);
  return {xProjectionShaderPtr, yProjectionShaderPtr};
}

void MercatorProjection::setUniformAttributes(GfxDriver::Material& activeMaterial) {
#ifdef HAVE_CUDA
  auto xmin_bounds = MercatorTransformationPolicy::transformX(_xbounds[0]);
  auto xmax_bounds = MercatorTransformationPolicy::transformX(_xbounds[1]);
  double xscale = 1.0 / (xmax_bounds - xmin_bounds);

  auto ymin_bounds = MercatorTransformationPolicy::transformY(_ybounds[0]);
  auto ymax_bounds = MercatorTransformationPolicy::transformY(_ybounds[1]);
  double yscale = 1.0 / (ymax_bounds - ymin_bounds);

  ::GfxDriver::Math::Matrix2d<double> viewProjMatrix(
      {xscale, 0, 0, yscale, -1.0 * xmin_bounds, -1.0 * ymin_bounds});
#else
  // TODO(adb): If we don't have CUDA available, the projection will throw an error during
  // the transform step. Therefore, we can just set an empty matrix uniform when building
  // up the shaders.
  ::GfxDriver::Math::Matrix2d<double> viewProjMatrix({0, 0, 0, 0, 0, 0});
#endif  // HAVE_CUDA
  activeMaterial.setUniformAttribute("uProjectionViewProjMatrix",
                                     viewProjMatrix.getDataArrayRef());
}

void MercatorProjection::initShaderSource() {
  xProjectionShaderPtr = std::make_shared<ProjectionShader>("x");

  xProjectionShaderPtr->addUniform("dmat3x2", "uProjectionViewProjMatrix");
  xProjectionShaderPtr->addFunctionArgument("<inTType>", "x");
  xProjectionShaderPtr->setFunctionBody(R"glsl(
    return <inTType>( (double(x) + uProjectionViewProjMatrix[2][0]) * uProjectionViewProjMatrix[0][0] * double(viewport.width) );
)glsl");

  yProjectionShaderPtr = std::make_shared<ProjectionShader>("y");

  yProjectionShaderPtr->addFunctionArgument("<inTType>", "y");
  yProjectionShaderPtr->setFunctionBody(R"glsl(
    return <inTType>( (double(y) + uProjectionViewProjMatrix[2][1]) * uProjectionViewProjMatrix[1][1] * double(viewport.height) );
)glsl");
}

}  // namespace QueryRenderer
