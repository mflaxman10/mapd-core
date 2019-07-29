#ifndef QUERYRENDERER_QUERYRENDERER_H_
#define QUERYRENDERER_QUERYRENDERER_H_

#include "PerGpuData.h"
#include "RenderQueryExecuteTypes.h"
#include "Types.h"

#include <string>

class Executor;

namespace CudaMgr_Namespace {
class CudaMgr;
}

namespace QueryRenderer {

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
  explicit QueryRenderer(CudaMgr_Namespace::CudaMgr* cudaMgr,
                         const RenderSession* render_session,
                         RootCache& qrmGpuCache,
                         GfxDriver::ShaderManager& shaderMgr,
                         const bool doHitTest = false,
                         const bool doDepthTest = false) noexcept;
  ~QueryRenderer() = default;

  // TEMPORARY ACCESSOR (scb)
  // This only exists to help bridge to detaching QRC from this class and
  // changing RenderSession to store a QueryRendererContext instead of
  // a QueryRenderer
  QueryRendererContext& getQueryRendererContext() const { return *ctx_; }

  void setJSONConfig(const std::string& configJSON);

  //
  // Rendering
  //

  // Distributed rendering entry point (single or multi-gpu)
  RawRenderData renderRawData();

  // Local rendering entry point (single or multi-gpu)
  // TODO: std::optional<int> compressionLevel
  PngData renderToPng(int compressionLevel = -1);

  // Primary rendering loop
  // TODO(scb): This is static so that eglCompositor can call it without a pointer
  // to a specific renderer instance. Once we have renderer singleton(s) then it
  // can be changed
  static void renderPasses(const QueryRendererContext& ctx,
                           const std::set<GpuId>& usedGpus,
                           PerPassGpuCBFunc perPassGpuCB,
                           PassCompleteCBFunc passCompleteCB);

  // Composite images from a distributed renderer. Expects a valid distributed compositor
  PngData compositeRenderDataToPng(const std::vector<RawRenderData>& buffers,
                                   int compressionLevel);

  void applyProjectionTransforms() const;

 private:
  RootCache& global_context_;

  // Rendered 'scene' for this render session.
  // TODO(scb) move to RenderSession (replacing this class)
  QueryRendererContextUqPtr ctx_;

  void resizeFramebuffers(int width, int height);
  void render(const std::set<GpuId>& usedGpus);
  QueryFramebuffer* runAntialiasingPass(RootPerGpuData* gpuData,
                                        QueryFramebuffer& rndrFbo);
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERER_H_
