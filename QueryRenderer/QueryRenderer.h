#ifndef QUERYRENDERER_QUERYRENDERER_H_
#define QUERYRENDERER_QUERYRENDERER_H_

#include "PerGpuData.h"
#include "Types.h"

#include <string>

namespace QueryRenderer {

struct RawRenderData;
class PngData;

class QueryRenderer {
 public:
  explicit QueryRenderer(GlobalRenderContext& globalContext) noexcept;
  ~QueryRenderer() = default;

  // Primary rendering loop
  void renderPasses(const QueryRendererContext& ctx,
                    const std::set<GpuId>& usedGpus,
                    PerPassGpuCBFunc perPassGpuCB,
                    PassCompleteCBFunc passCompleteCB) const;

  // Local rendering entry point (single or multi-gpu)
  PngData renderToPng(QueryRendererContext& ctx, int compressionLevel) const;

  // Distributed rendering entry point (single or multi-gpu)
  RawRenderData renderRawData(QueryRendererContext& ctx) const;

  // Composite images from a distributed renderer. Expects a valid distributed compositor
  PngData compositeRenderDataToPng(QueryRendererContext& ctx,
                                   const std::vector<RawRenderData>& buffers,
                                   int compressionLevel) const;

  // Spatially transform data for any marks with projections
  void applyProjectionTransforms(QueryRendererContext& ctx) const;

 private:
  GlobalRenderContext& global_context_;

  void render(QueryRendererContext& ctx, const std::set<GpuId>& usedGpus) const;
  QueryFramebuffer* runAntialiasingPass(const QueryRendererContext& ctx,
                                        RootPerGpuData& gpuData,
                                        QueryFramebuffer& rndrFbo) const;
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERER_H_
