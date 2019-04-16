#ifndef QUERYRENDERER_MARKS_PROJECTIONPOLICY_H_
#define QUERYRENDERER_MARKS_PROJECTIONPOLICY_H_

#include "../Projections/Projection.h"
#include "BaseMark.h"

#include <GfxDriver/ShaderCompiler/ShaderManager.h>

namespace QueryRenderer {
class MarkProjectionShaderPolicy : public ProjectionShaderPolicy {
 public:
  MarkProjectionShaderPolicy(const BaseMark::PropMap& props) : proj_props_(props) {}
  ~MarkProjectionShaderPolicy() override {}

  inline bool isProjectionProp(const BaseRenderProperty* prop) const {
    return proj_props_.find(prop) != proj_props_.end();
  }

  inline bool isProjectionProp(const std::string& prop_name) const {
    const auto& prop_name_lookup = proj_props_.get<BaseMark::PropertyName>();
    return prop_name_lookup.find(prop_name) != prop_name_lookup.end();
  }

  void updateShader(::GfxDriver::ShaderManager::Builder& builder,
                    const ProjectionShaderShPtr& xProjectionShaderSrcPtr,
                    const ProjectionShaderShPtr& yProjectionShaderSrcPtr) const final;

 private:
  // stores the properties from the mark that are projection-enabled
  BaseMark::PropMap proj_props_;
  static constexpr char DeclFuncNameStr[] = "projectx";
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_PROJECTIONPOLICY_H_
