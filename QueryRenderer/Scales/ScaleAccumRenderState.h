#pragma once

#include <boost/noncopyable.hpp>

#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Rendering/RenderAccumStats.h"
#include "QueryRenderer/Scales/Types.h"
#include "QueryRenderer/Types.h"
#include "QueryRenderer/Utils/AnyDataType.h"

namespace QueryRenderer {

class QueryFramebuffer;

class ScaleAccumRenderState : boost::noncopyable {
 public:
  static const uint32_t max_textures;

  explicit ScaleAccumRenderState(ScaleAccumState& sar);
  ScaleAccumRenderState() = delete;
  ~ScaleAccumRenderState();

  void bindPercentUniforms(gfx::Material& material,
                           const std::string& extra_suffix,
                           const AnyDataType* pct_cat_val,
                           const AnyDataType* pct_margin_val);
  void bindUniforms(gfx::Material& material,
                    const std::string& extra_suffix,
                    const AnyDataType* pct_cat_val,
                    const AnyDataType* pct_margin_val);

  void initGpuResources(QueryRendererContext& render_context, bool is_initializing);
  std::vector<gfx::Texture2d*>& getTextureArrayRef(const GpuId gpu_id);  // made non-const

  void preRender(const GpuId gpu_id, const uint32_t width, const uint32_t height);
  void postRender(const GpuId gpu_id);

  gfx::Material* get2ndPassMaterialSingle(const GpuId gpu_id);
  gfx::Material* get2ndPassMaterialArray(const GpuId gpu_id);
  gfx::Pipeline* getPipelineSingle(const GpuId gpu_id);
  gfx::Pipeline* getPipelineArray(const GpuId gpu_id);

  // facades to ScaleAccumState as needed by AccumRenderer
  // @TODO(se/scb) make mo better
  AccumulatorType getAccumulatorType() const;
  bool getDoFindMinDensity() const;
  bool getDoFindMaxDensity() const;
  bool getDoFindStdDev() const;
  uint32_t getMinDensity() const;
  uint32_t getMaxDensity() const;
  uint8_t getNumMinStdDev() const;
  uint8_t getNumMaxStdDev() const;
  void setAccumStats(RenderAccumStatsUqPtr&& accum_stats) const;
  BaseScale& getParentScale() const;

 private:
  ScaleAccumState& scale_accum_state_;

  class PerGpuData;
  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  PerGpuDataMap per_gpu_data_map_;

  enum PipelineIndex { kSingle, kArray };
  gfx::PipelineDescriptorUqPtr pipeline_descriptor_;

  void clearResources();
  void destroyPipelines();

  PerGpuData& getGpuData(GpuId gpu_id);
};

}  // namespace QueryRenderer
