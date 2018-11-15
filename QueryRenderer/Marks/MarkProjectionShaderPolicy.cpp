#include "MarkProjectionShaderPolicy.h"

namespace QueryRenderer {

constexpr char MarkProjectionShaderPolicy::DeclFuncNameStr[];

void MarkProjectionShaderPolicy::updateShader(
    std::string& markShaderSrc,
    const ProjectionShaderShPtr& xProjectionShaderSrcPtr,
    const ProjectionShaderShPtr& yProjectionShaderSrcPtr) const {
  auto declFuncRange =
      ShaderUtils::getGLSLFunctionBounds(markShaderSrc, std::string(DeclFuncNameStr));

  if (declFuncRange.empty()) {
    return;
  }

  const auto insert_pos = declFuncRange.begin() - markShaderSrc.begin();
  auto xDeclStr = xProjectionShaderSrcPtr->getDecl();
  markShaderSrc.insert(insert_pos, xDeclStr);

  auto yDeclStr = yProjectionShaderSrcPtr->getDecl();
  markShaderSrc.insert(insert_pos, yDeclStr);

  for (const auto& prop : proj_props_) {
    const auto prop_name = prop->getName();
    const auto prop_type_str =
        (prop->isDecimal() ? prop->getDecimalTypeGL()->glslType() : "inT" + prop_name);
    const auto project_func = "project" + prop_name;
    switch (prop_name[0]) {
      case 'x':
        Projection::updateShaderFunction(
            markShaderSrc, project_func, prop_type_str, xProjectionShaderSrcPtr);
        break;
      case 'y':
        Projection::updateShaderFunction(
            markShaderSrc, project_func, prop_type_str, yProjectionShaderSrcPtr);
        break;
      default:
        CHECK(false) << "not a valid position property name: " << prop_name
                     << ". It must start with an x or y.";
    }
  }
}

}  // namespace QueryRenderer
