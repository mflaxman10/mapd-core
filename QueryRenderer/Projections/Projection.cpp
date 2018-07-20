#include "Projection.h"
#include <Rendering/Math/Matrix2d.h>
#include "../Data/Utils.h"
#include "../Utils/CudaUtils.h"
#include "../Utils/ShaderUtils.h"

#include "Mercator/MercatorPolicy.h"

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
  RUNTIME_EX_ASSERT(!markFuncRange.empty(),
                    "MarkProjectionUpdate: Cannot find a properly defined \"" + funcName +
                        "\" function in the vertex shader.");

  boost::replace_range(markShaderSrc, markFuncRange, func);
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
              this->_ctx->getUserWidgetIds(),
              obj,
              "the \"bounds\" property for mercator projections must be an object."));

      const rapidjson::Value& boundsObj = itr->value;
      if ((itr = boundsObj.FindMember("x")) != boundsObj.MemberEnd()) {
        RUNTIME_EX_ASSERT(itr->value.IsArray(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getUserWidgetIds(),
                              boundsObj,
                              "members of the \"bounds\" property for mercator "
                              "projections must contain arrays."));

        auto xBoundsArr = itr->value.GetArray();
        RUNTIME_EX_ASSERT(xBoundsArr.Size() == 2 && xBoundsArr[0].IsNumber() &&
                              xBoundsArr[1].IsNumber(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getUserWidgetIds(),
                              itr->value,
                              "the \"bounds\" property \"x\" array must be of size 2 and "
                              "each element must be a number."));
        _xbounds = {xBoundsArr[0].GetDouble(), xBoundsArr[1].GetDouble()};
      }

      if ((itr = boundsObj.FindMember("y")) != boundsObj.MemberEnd()) {
        RUNTIME_EX_ASSERT(itr->value.IsArray(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getUserWidgetIds(),
                              obj,
                              "members of the \"bounds\" property for mercator "
                              "projections must contain arrays."));

        auto yBoundsArr = itr->value.GetArray();
        RUNTIME_EX_ASSERT(yBoundsArr.Size() == 2 && yBoundsArr[0].IsNumber() &&
                              yBoundsArr[1].IsNumber(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getUserWidgetIds(),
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
    const RootCache* root_cache_ptr) const {
#ifdef HAVE_CUDA
  auto query_data_layout = getDataLayoutForAttribute(data_ptr, "x");
  CHECK(query_data_layout == getDataLayoutForAttribute(data_ptr, "y"));

  if (query_data_layout && !query_data_layout->hasSpatialProjection()) {
    const auto gl_layout = data_ptr->getAttributeGLDataLayout("x");

    CudaMappedBuffers::InputMap inputs;
    inputs.emplace("x", query_data_layout->getAttrSQLTypeInfo("x"), gl_layout);

    CudaMappedBuffers mappedBuffers(cuda_mgr_ptr, root_cache_ptr);
    auto bufferInfo = mappedBuffers.getCudaBuffersForInputs(data_ptr, inputs);

    auto perGpuWork =
        [cuda_mgr_ptr, &gl_layout](
            const size_t gpu_idx,
            const std::unordered_map<QueryBufferShPtr, CudaHandle>& buffer_map) {
          cuda_mgr_ptr->setContext(gpu_idx);
          for (const auto& buf_itr : buffer_map) {
            Projection::applyProjectionTransform(buf_itr.second.handle,
                                                 buf_itr.second.numBytes,
                                                 gl_layout,
                                                 MercatorTransformationPolicy());
          }
        };

    if (mappedBuffers.mapped_buffers.size() == 1) {
      const auto gpu_itr = mappedBuffers.mapped_buffers.begin();
      perGpuWork(gpu_itr->first, gpu_itr->second);
    } else {
      std::vector<std::future<void>> threads;
      for (const auto& gpu_itr : mappedBuffers.mapped_buffers) {
        threads.push_back(
            std::async(std::launch::async, perGpuWork, gpu_itr.first, gpu_itr.second));
      }
      for (auto& child : threads) {
        child.wait();
      }
      for (auto& child : threads) {
        child.get();
      }
    }

    query_data_layout->setSpatialProjection(ProjectionType::MERCATOR);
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

void MercatorProjection::bindUniformsToRenderer(
    ::Rendering::GL::Resources::GLShader* activeShader) {
#ifdef HAVE_CUDA
  auto xmin_bounds = MercatorTransformationPolicy::transformX(_xbounds[0]);
  auto xmax_bounds = MercatorTransformationPolicy::transformX(_xbounds[1]);
  double xscale = 1.0 / (xmax_bounds - xmin_bounds);

  auto ymin_bounds = MercatorTransformationPolicy::transformY(_ybounds[0]);
  auto ymax_bounds = MercatorTransformationPolicy::transformY(_ybounds[1]);
  double yscale = 1.0 / (ymax_bounds - ymin_bounds);

  ::Rendering::Math::Matrix2d<double> viewProjMatrix(
      {xscale, 0, 0, yscale, -1.0 * xmin_bounds, -1.0 * ymin_bounds});
#else
  // TODO(adb): If we don't have CUDA available, the projection will throw an error during
  // the transform step. Therefore, we can just set an empty matrix uniform when building
  // up the shaders.
  ::Rendering::Math::Matrix2d<double> viewProjMatrix({0, 0, 0, 0, 0, 0});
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
