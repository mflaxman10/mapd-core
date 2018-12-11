#include "Projection.h"
#include <GfxDriver/Math/Matrix2d.h>
#include "../Data/Utils.h"
#include "../Utils/CudaUtils.h"
#include "../Utils/ShaderUtils.h"

#include "Mercator/MercatorPolicy.h"

#ifdef HAVE_CUDA
#include <thrust/device_ptr.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

void Projection::updateShaderFunction(
    std::string& markShaderSrc,
    const std::string& funcName,
    const std::string& funcType,
    const ProjectionShaderShPtr& projectionShaderSrcPtr) {
  auto funcDeclaration =
      projectionShaderSrcPtr->getFunctionDeclaration(funcName, funcType);
  auto funcBody = projectionShaderSrcPtr->getFunctionBody();

  auto func = funcDeclaration + "{\n" + funcBody + "}";
  boost::replace_all(func, "<inTType>", funcType);

  auto markFuncRange = ShaderUtils::getGLSLFunctionBounds(markShaderSrc, funcName);

  if (!markFuncRange.empty()) {
    boost::replace_range(markShaderSrc, markFuncRange, func);
  }
}

bool MercatorProjection::updateFromJSONObj(const rapidjson::Value& obj,
                                           const rapidjson::Pointer& objPath) {
  if (!this->_ctx->isJSONCacheUpToDate(this->_jsonPath, obj)) {
    rapidjson::Value::ConstMemberIterator itr;

    std::string boundsProp = "bounds";

    if ((itr = obj.FindMember(boundsProp.c_str())) != obj.MemberEnd()) {
      RUNTIME_EX_ASSERT(
          itr->value.IsObject(),
          RapidJSONUtils::getJsonParseErrorStr(
              this->_ctx->getRenderSession(),
              obj,
              "the \"bounds\" property for mercator projections must be an object."));

      const rapidjson::Value& boundsObj = itr->value;
      if ((itr = boundsObj.FindMember("x")) != boundsObj.MemberEnd()) {
        RUNTIME_EX_ASSERT(itr->value.IsArray(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getRenderSession(),
                              boundsObj,
                              "members of the \"bounds\" property for mercator "
                              "projections must contain arrays."));

        auto xBoundsArr = itr->value.GetArray();
        RUNTIME_EX_ASSERT(xBoundsArr.Size() == 2 && xBoundsArr[0].IsNumber() &&
                              xBoundsArr[1].IsNumber(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getRenderSession(),
                              itr->value,
                              "the \"bounds\" property \"x\" array must be of size 2 and "
                              "each element must be a number."));
        _xbounds = {xBoundsArr[0].GetDouble(), xBoundsArr[1].GetDouble()};
      }

      if ((itr = boundsObj.FindMember("y")) != boundsObj.MemberEnd()) {
        RUNTIME_EX_ASSERT(itr->value.IsArray(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getRenderSession(),
                              obj,
                              "members of the \"bounds\" property for mercator "
                              "projections must contain arrays."));

        auto yBoundsArr = itr->value.GetArray();
        RUNTIME_EX_ASSERT(yBoundsArr.Size() == 2 && yBoundsArr[0].IsNumber() &&
                              yBoundsArr[1].IsNumber(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getRenderSession(),
                              itr->value,
                              "the \"bounds\" property \"y\" array must be of size 2 and "
                              "each element must be a number."));
        _ybounds = {yBoundsArr[0].GetDouble(), yBoundsArr[1].GetDouble()};
      }
    }
    return true;
  } else {
    return false;
  }
}

void MercatorProjection::applyProjectionTransformToData(
    const QueryDataTableShPtr data_ptr,
    const CudaMgr_Namespace::CudaMgr* cuda_mgr_ptr,
    const RootCache* root_cache_ptr,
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

  CudaMappedBuffers::InputMap inputs;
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
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          "Applying projections to mark coordinate properties \"" +
          coord_prop.x_prop->getName() + "\" (" +
          RapidJSONUtils::getPointerPath(coord_prop.x_prop->getJsonPath()) + ") and \"" +
          coord_prop.y_prop->getName() + "\" (" +
          RapidJSONUtils::getPointerPath(coord_prop.y_prop->getJsonPath()) +
          ") is not currently supported for non data referenced properties."))
    }
  }

  if (inputs.size()) {
    CudaMappedBuffers buffer_interop_handler(cuda_mgr_ptr, root_cache_ptr);
    auto all_input_info =
        buffer_interop_handler.getCudaBuffersForInputs(data_ptr, inputs);

    auto perGpuWork = [cuda_mgr_ptr](const auto& gpu_item,
                                     const auto& data_layout,
                                     const auto& x_attr_name,
                                     const auto& y_attr_name) {
      cuda_mgr_ptr->setContext(gpu_item.first);
      const auto offset = gpu_item.second.buf->getOffsetBytes(data_layout);
      const auto bytestouse = gpu_item.second.buf->getNumUsedBytes(data_layout);
      Projection::applyProjectionTransform(
#ifdef HAVE_CUDA
          reinterpret_cast<int8_t*>(
              ::thrust::raw_pointer_cast(gpu_item.second.thrustDataPtr + offset)),
#else
          nullptr,
#endif  // HAVE_CUDA
          bytestouse,
          data_layout,
          x_attr_name,
          y_attr_name,
          gpu_item.second.invalidKey.get(),
          MercatorTransformationPolicy());
    };
    for (auto& input_info : all_input_info) {
      if (input_info.bufferDataMap.size()) {
        if (input_info.bufferDataMap.size() == 1) {
          perGpuWork(*(input_info.bufferDataMap.begin()),
                     input_info.dataLayout,
                     input_info.attrName,
                     xy_map.at(input_info.attrName));
        } else {
          std::vector<std::future<void>> threads;
          for (auto& item : input_info.bufferDataMap) {
            threads.push_back(std::async(std::launch::async,
                                         perGpuWork,
                                         item,
                                         input_info.dataLayout,
                                         input_info.attrName,
                                         xy_map.at(input_info.attrName)));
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

void MercatorProjection::bindUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader) {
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
  activeShader->setUniformAttribute("uProjectionViewProjMatrix",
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
