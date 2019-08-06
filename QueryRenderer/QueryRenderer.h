#ifndef QUERYRENDERER_QUERYRENDERER_H_
#define QUERYRENDERER_QUERYRENDERER_H_

#include "PerGpuData.h"
#include "Types.h"

#include <string>

namespace QueryRenderer {

struct RawRenderData;
class PngData;

// TODO(scb): Consider other approaches to the single vs multi-gpu branching,
// using interface classes or templates. This class is likely to have
// a Vulkan implementation too, so we'd end up with something like:
// IRenderer > GLRendererBase > GLRendererSingle / GLRendererMulti
// IRenderer > VKRendererBase > VKRendererSingle / VKRendererMulti
// which seems a bit excessive?
// TODO(scb): Regardless of the above, this MUST be renamed, since
// a class with the same name as the namespace it resides in is incorrect.
class QueryRenderer {
 public:
  explicit QueryRenderer(GlobalRenderContext& globalContext) noexcept;
  ~QueryRenderer() = default;

  //  void setJSONConfig(QueryRendererContext& ctx, const std::string& configJSON) const;

  //
  // Rendering
  //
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

  void applyProjectionTransforms(QueryRendererContext& ctx) const;

 private:
  GlobalRenderContext& global_context_;

  void resizeFramebuffers(const QueryRendererContext& ctx) const;
  void render(QueryRendererContext& ctx, const std::set<GpuId>& usedGpus) const;
  QueryFramebuffer* runAntialiasingPass(const QueryRendererContext& ctx,
                                        RootPerGpuData* gpuData,
                                        QueryFramebuffer& rndrFbo) const;
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERER_H_
