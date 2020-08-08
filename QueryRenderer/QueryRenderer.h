#pragma once

#include <string>

#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Types.h"

namespace QueryRenderer {

struct RawRenderData;
class PngData;

class QueryRenderer {
 public:
  explicit QueryRenderer(GlobalRenderContext& global_ctx) noexcept;
  ~QueryRenderer() = default;

  // Primary rendering loop
  void renderPasses(const QueryRendererContext& ctx,
                    const std::set<GpuId>& used_gpus,
                    PerPassGpuCBFunc per_pass_gpu_callback,
                    PassCompleteCBFunc pass_complete_callback) const;

  // Local rendering entry point (single or multi-gpu)
  PngData renderToPng(QueryRendererContext& ctx, int compression_level) const;

  // Distributed rendering entry point (single or multi-gpu)
  RawRenderData renderRawData(QueryRendererContext& ctx) const;

  // Composite images from a distributed renderer. Expects a valid distributed compositor
  PngData compositeRenderDataToPng(QueryRendererContext& ctx,
                                   const std::vector<RawRenderData>& buffers,
                                   int compression_level) const;

  // Spatially transform data for any marks with projections
  void applyProjectionTransforms(QueryRendererContext& ctx) const;

 private:
  GlobalRenderContext& global_context_;

  void render(QueryRendererContext& ctx, const std::set<GpuId>& used_gpus) const;
  QueryFramebuffer* runAntialiasingPass(const QueryRendererContext& ctx,
                                        RootPerGpuData& gpu_data,
                                        QueryFramebuffer& render_fbo) const;
};

};  // namespace QueryRenderer
