#include "Projection.h"
#include "../Utils/ShaderUtils.h"
#include <Rendering/Math/Matrix2d.h>

namespace QueryRenderer {

void Projection::UpdateShaderFunction(std::string& markShaderSrc,
                                      const std::string& funcName,
                                      const std::string& funcType,
                                      const ProjectionShaderShPtr& projectionShaderSrcPtr) {
  auto funcDeclaration = projectionShaderSrcPtr->getFunctionDeclaration(funcName, funcType);
  auto funcBody = projectionShaderSrcPtr->getFunctionBody();

  auto func = funcDeclaration + "{\n" + funcBody + "}";
  boost::replace_all(func, "<outTType>", funcType);

  auto markFuncRange = ShaderUtils::getGLSLFunctionBounds(markShaderSrc, funcName);
  RUNTIME_EX_ASSERT(
      !markFuncRange.empty(),
      "MarkProjectionUpdate: Cannot find a properly defined \"" + funcName + "\" function in the vertex shader.");

  boost::replace_range(markShaderSrc, markFuncRange, func);
}

bool MercatorProjection::updateFromJSONObj(const rapidjson::Value& obj, const rapidjson::Pointer& objPath) {
  if (!this->_ctx->isJSONCacheUpToDate(this->_jsonPath, obj)) {
    rapidjson::Value::ConstMemberIterator itr;

    std::string boundsProp = "bounds";

    if ((itr = obj.FindMember(boundsProp.c_str())) != obj.MemberEnd()) {
      RUNTIME_EX_ASSERT(
          itr->value.IsObject(),
          RapidJSONUtils::getJsonParseErrorStr(this->_ctx->getUserWidgetIds(),
                                               obj,
                                               "the \"bounds\" property for mercator projections must be an object."));

      const rapidjson::Value& boundsObj = itr->value;
      if ((itr = boundsObj.FindMember("x")) != boundsObj.MemberEnd()) {
        RUNTIME_EX_ASSERT(itr->value.IsArray(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getUserWidgetIds(),
                              boundsObj,
                              "members of the \"bounds\" property for mercator projections must contain arrays."));

        auto xBoundsArr = itr->value.GetArray();
        RUNTIME_EX_ASSERT(
            xBoundsArr.Size() == 2 && xBoundsArr[0].IsNumber() && xBoundsArr[1].IsNumber(),
            RapidJSONUtils::getJsonParseErrorStr(
                this->_ctx->getUserWidgetIds(),
                itr->value,
                "the \"bounds\" property \"x\" array must be of size 2 and each element must be a number."));
        _xbounds = {xBoundsArr[0].GetDouble(), xBoundsArr[1].GetDouble()};
      }

      if ((itr = boundsObj.FindMember("y")) != boundsObj.MemberEnd()) {
        RUNTIME_EX_ASSERT(itr->value.IsArray(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getUserWidgetIds(),
                              obj,
                              "members of the \"bounds\" property for mercator projections must contain arrays."));

        auto yBoundsArr = itr->value.GetArray();
        RUNTIME_EX_ASSERT(
            yBoundsArr.Size() == 2 && yBoundsArr[0].IsNumber() && yBoundsArr[1].IsNumber(),
            RapidJSONUtils::getJsonParseErrorStr(
                this->_ctx->getUserWidgetIds(),
                itr->value,
                "the \"bounds\" property \"y\" array must be of size 2 and each element must be a number."));
        _ybounds = {yBoundsArr[0].GetDouble(), yBoundsArr[1].GetDouble()};
      }
    }
    return true;
  } else {
    return false;
  }
}

ProjectionShaderShPtrPair MercatorProjection::getShaderSrc() {
  CHECK(xProjectionShaderPtr);
  CHECK(yProjectionShaderPtr);
  return {xProjectionShaderPtr, yProjectionShaderPtr};
}

void MercatorProjection::bindUniformsToRenderer(::Rendering::GL::Resources::GLShader* activeShader) {
  auto xmin_bounds = _projectx(_xbounds[0]);
  auto xmax_bounds = _projectx(_xbounds[1]);
  float xscale = 1.0 / (xmax_bounds - xmin_bounds);

  auto ymin_bounds = _projecty(_ybounds[0]);
  auto ymax_bounds = _projecty(_ybounds[1]);
  float yscale = 1.0 / (ymax_bounds - ymin_bounds);

  ::Rendering::Math::Matrix2d<float> viewProjMatrix(
      {xscale, 0, 0, yscale, -1.0f * xscale * xmin_bounds, -1.0f * yscale * ymin_bounds});
  activeShader->setUniformAttribute("uProjectionViewProjMatrix", viewProjMatrix.getDataArrayRef());
}

float MercatorProjection::_projectx(const double in) const {
  return (static_cast<float>(in) + 180.0f) / 360.0f;
}

float MercatorProjection::_projecty(const double in) const {
  return log(tan((90.0f + static_cast<float>(in)) * M_PI / 360.0f)) / 180.0f;
}

void MercatorProjection::_initShaderSource() {
  xProjectionShaderPtr = std::make_shared<ProjectionShader>("x");

  xProjectionShaderPtr->addUniform("mat3x2", "uProjectionViewProjMatrix");
  xProjectionShaderPtr->addFunctionArgument("<outTType>", "x");
  xProjectionShaderPtr->setFunctionBody(R"glsl(
    float xProjected = ( (float(x) + 180.0)/360.0 );
    return <outTType>( (xProjected * uProjectionViewProjMatrix[0][0] + uProjectionViewProjMatrix[2][0]) *  viewport.width );
)glsl");

  yProjectionShaderPtr = std::make_shared<ProjectionShader>("y");

  yProjectionShaderPtr->addDefine("M_PI", "3.1415926535897932384626433832795");
  yProjectionShaderPtr->addFunctionArgument("<outTType>", "y");
  yProjectionShaderPtr->setFunctionBody(R"glsl(
    float yProjected = log(tan((90.0 + float(y))*M_PI / 360.0)) / 180.0;
    return <outTType>( (yProjected * uProjectionViewProjMatrix[1][1] + uProjectionViewProjMatrix[2][1]) *  viewport.height );
)glsl");
}

}  // namespace QueryRenderer