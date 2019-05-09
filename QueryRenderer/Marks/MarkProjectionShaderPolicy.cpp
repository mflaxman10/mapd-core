#include "MarkProjectionShaderPolicy.h"

namespace QueryRenderer {

constexpr char MarkProjectionShaderPolicy::DeclFuncNameStr[];

void MarkProjectionShaderPolicy::updateShader(
    ::GfxDriver::ShaderManager::Builder& builder,
    const ProjectionShaderShPtr& xProjectionShaderSrcPtr,
    const ProjectionShaderShPtr& yProjectionShaderSrcPtr) const {
  // Add the uniform buffer declaration. Since there's currently just a single
  // UBO with a matrix, xDeclStr contains the actual body, and yDeclStr will be
  // be empty (or just newline).
  // TODO(scb) Builder should handle UBO constructions
  // const auto insert_pos = declFuncRange.begin() - markShaderSrc.begin();
  builder.insertBeforeFunction(
      DeclFuncNameStr, xProjectionShaderSrcPtr->getDecl(builder.isSpirvEnabled()));
  builder.insertBeforeFunction(
      DeclFuncNameStr, yProjectionShaderSrcPtr->getDecl(builder.isSpirvEnabled()));

  // TODO(scb): Fragile. Properties should have explicit flags for whether or not they
  // should be transformed by projections, and which axis to use
  for (const auto& prop : proj_props_) {
    const auto prop_name = prop->getName();
    const auto prop_type_str =
        (prop->isDecimal() ? prop->getDecimalTypeGL()->glslType() : "inT" + prop_name);
    const auto project_func = "project" + prop_name;
    switch (prop_name[0]) {
      case 'x':
        Projection::updateShaderFunction(
            builder, project_func, prop_type_str, xProjectionShaderSrcPtr);
        break;
      case 'y':
        Projection::updateShaderFunction(
            builder, project_func, prop_type_str, yProjectionShaderSrcPtr);
        break;
      default:
        CHECK(false) << "not a valid position property name: " << prop_name
                     << ". It must start with an x or y.";
    }
  }
}

}  // namespace QueryRenderer
