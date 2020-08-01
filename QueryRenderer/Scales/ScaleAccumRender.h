#pragma once

#include <rapidjson/document.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Rendering/RenderAccumStats.h"
#include "QueryRenderer/Scales/Types.h"
#include "QueryRenderer/Types.h"
#include "QueryRenderer/Utils/AnyDataType.h"

namespace QueryRenderer {

class QueryFramebuffer;

class ScaleAccumRender : boost::noncopyable {
 public:
  static const uint32_t max_textures;

  explicit ScaleAccumRender(BaseScale& parent_scale,
                            QueryRendererContext& render_context);
  ScaleAccumRender() = delete;
  ~ScaleAccumRender();

  AccumulatorType getType() const { return accumulator_type_; }
  bool supportsDomainCoercion() const;
  bool supportsCustomNullValue() const;

  static uint32_t convertNumTexturesToNumVals(const uint32_t num_textures,
                                              const AccumulatorType accum_type);

  // Percent accumulation
  void bindPercentUniforms(gfx::Material& material,
                           const std::string& extra_suffix,
                           const AnyDataType* pct_cat_val_ptr,
                           const AnyDataType* pct_margin_val_ptr);
  //
  // parsing
  //
  // return true to indicate the accumulator changed (will trigger shader rebuild)
  bool updateFromJSONObj(const JSONLocation& json_loc);

  void postScaleUpdateFromJSONObj(const bool scale_props_changed);

  // validity
  bool hasTypeChanged() const { return type_changed_; }
  bool hasNumTexturesChanged() const { return num_textures_changed_; }
  bool hasPctAccumChanged() const { return pct_accum_changed_; }
  void resetChangedFlags();

  // Serialization
  void toJSON(rapidjson::Value& obj, rapidjson::Document::AllocatorType& allocator) const;

  // uniforms
  void bindUniforms(gfx::Material& material,
                    const std::string& extra_suffix,
                    const AnyDataType* pct_cat_val_ptr,
                    const AnyDataType* pct_margin_val_ptr);

  //
  // Shaders
  //
  // Override the scale's shader template (needed for pct accumulation)
  // returns either an empty string or the name of an alternate template to use
  std::string getScaleShaderTemplateOverride() const;
  ScaleShaderUpdateFlags updateScaleShaderBuilder(
      const BaseScaleRef* scale_ref,
      gfx::ShaderManager::Builder& builder) const;
  std::string get1stPassFragSource(gfx::ShaderManager::Builder& builder);

  void bindScaleSubroutines(gfx::ShaderManager::Builder& builder);

  // textures
  void initGpuResources(QueryRendererContext& render_context, bool is_initializing);
  std::vector<gfx::Texture2d*>& getTextureArrayRef(
      const GpuId& gpu_id);  // made non-const
  uint32_t getNumTextures();

  void preRender(const GpuId& gpu_id);
  void postRender(const GpuId& gpu_id);

  //
  // Percent Accumulation
  //
  gfx::TypeGLSLShPtr getPercentTypeGLSL() const;
  const AnyDataType* getPercentCategoryVal() const;
  const AnyDataType* getPercentMargin() const;

  // Logging
  // FIXME(scb) - verify output is useful
  std::string toString() const;

  // added (some maybe temporary)
  BaseScale& getParentScale() const { return parent_scale_; }
  bool doFindMinDensity() const { return do_find_min_density_; }
  bool doFindMaxDensity() const { return do_find_max_density_; }
  bool doFindStdDev() const { return do_find_std_dev_; }
  uint32_t getMinDensity() const { return min_density_; }
  uint32_t getMaxDensity() const { return max_density_; }
  uint8_t getNumMinStdDev() const { return num_min_std_dev_; }
  uint8_t getNumMaxStdDev() const { return num_max_std_dev_; }
  gfx::Material* get2ndPassMaterialSingle(const GpuId& gpu_id);
  gfx::Material* get2ndPassMaterialArray(const GpuId& gpu_id);
  gfx::Pipeline* getPipelineSingle(const GpuId& gpu_id);
  gfx::Pipeline* getPipelineArray(const GpuId& gpu_id);
  void setAccumStats(const RenderAccumStats& accum_stats);

 private:
  BaseScale& parent_scale_;
  AccumulatorType accumulator_type_;
  QueryRendererContext& render_context_;

  bool type_changed_;
  bool scale_props_changed_;

  class PerGpuData;
  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  PerGpuDataMap per_gpu_data_map_;

  enum PipelineIndex { kSingle, kArray };
  gfx::PipelineDescriptorUqPtr pipeline_descriptor_;

  uint32_t num_values_;
  uint32_t num_textures_;
  bool num_values_changed_;
  bool num_textures_changed_;

  // dirty flag for the accum 2nd pass shader
  bool is_shader_dirty_;

  // changed flags that affect the accum 2nd pass shader
  void setTypeChanged() {
    is_shader_dirty_ = true;
    type_changed_ = true;
  }
  void setScalePropsChanged() {
    is_shader_dirty_ = true;
    scale_props_changed_ = true;
  }
  void setNumValsChanged() {
    is_shader_dirty_ = true;
    num_values_changed_ = true;
  }
  void setFindDensityExtentsChanged() { is_shader_dirty_ = true; }

  uint8_t num_min_std_dev_;
  uint32_t min_density_;
  bool do_find_min_density_;

  uint8_t num_max_std_dev_;
  uint32_t max_density_;
  bool do_find_max_density_;
  bool do_find_std_dev_;
  std::unique_ptr<RenderAccumStats> accum_stats_;

  std::unique_ptr<AnyDataType> pct_cat_val_ptr_;
  std::unique_ptr<AnyDataType> pct_margin_val_ptr_;
  bool pct_accum_changed_;

  // using this bool to determine whether the gpu resources for an accumulator
  // scale were just built in the current render configuration update.
  // initGpuResources() can be called from 2 locations, in BaseScaleRef and
  // QueryRendererContext classes. The former builds the gpu resources because
  // we know at that point whether a scale is used by a mark or not - we don't
  // want to build the resources if the scale isn't used by a mark anywhere.
  // QueryRendererContext updates the gpu resources (rebuilds shaders or
  // resizes). just_built_ is a flag used solely for saying whether the
  // resources were build in the same update loop to prevent possible
  // duplication of effort.

  // TODO(scb) - a better approach might be to have a list/set of things in QRC that
  // needs to init/destroy gpu resources. This would simplify the call once problem
  // while also creating a centralized point (the list iterator) to track down
  // leakages and such. We can use std::function objects for the actual init/clear
  // functions, but I would wrap these in a light interface class and store that
  // instead of a tuple of function pointers (easier to add debugging, reflection,
  // etc. stuff to an interface struct/class)
  bool just_built_;

  void clearResources();
  void destroyPipelines();

  std::string getSubroutineName() const;

  // Build the full-screen shader that will gather the results from the
  // first accumulation pass and generate a final color mapped image
  // num_textures is per-gpu, tex-arrays are for multi-gpu or distributed compositors
  using ShaderBuilderPair = std::pair<gfx::ShaderManager::BuilderUqPtrVector,
                                      gfx::ShaderManager::BuilderUqPtrVector>;
  ShaderBuilderPair get2ndPassShaderBuilders(uint32_t num_textures);
  void buildSubroutineBindings(gfx::ShaderManager::Builder& builder);

  std::string getPercentCategoryUniformName() const;
  std::string getPercentMarginUniformName() const;

  void setNumVals(const uint32_t num_vals);

  PerGpuData& getGpuData(GpuId gpu_id);
};

}  // namespace QueryRenderer
