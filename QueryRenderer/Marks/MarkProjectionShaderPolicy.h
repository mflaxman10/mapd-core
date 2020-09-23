#pragma once

#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/Projections/Projection.h"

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

  void updateShader(gfx::ShaderManager::Builder& builder,
                    const ProjectionShaderShPtr& x_projection_shader_src,
                    const ProjectionShaderShPtr& y_projection_shader_src) const final;

 private:
  // stores the properties from the mark that are projection-enabled
  BaseMark::PropMap proj_props_;
};

}  // namespace QueryRenderer
