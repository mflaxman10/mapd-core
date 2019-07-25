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

class QueryRenderer {
 public:
  explicit QueryRenderer(CudaMgr_Namespace::CudaMgr* cudaMgr,
                         const RenderSession* render_session,
                         RootCache& qrmGpuCache,
                         GfxDriver::ShaderManager& shaderMgr,
                         const bool doHitTest = false,
                         const bool doDepthTest = false) noexcept;
  ~QueryRenderer();

  // Resizes framebuffers and hit test buffers.
  // TODO(scb): argument to be made for QRC owning the public API
  // for this function.
  void setWidthHeight(size_t width, size_t height);

  void setJSONConfig(const std::string& configJSON, bool forceUpdate = false);

  //
  // Executor interaction
  //
  void setQueryExecutionParams(Executor* executor,
                               QueryParseCB parseFunc,
                               QueryExecCB execFunc,
                               std::shared_ptr<RenderQueryExecuteTimer>& renderTimer,
                               const int16_t node_idx = -1);
  void unsetQueryExecutionParams();

  void applyProjectionTransforms() const;

  //
  // Rendering
  //

  // Distributed rendering entry point (single or multi-gpu)
  RawRenderData renderRawData();

  // Local rendering entry point (single or multi-gpu)
  PngData renderToPng(int compressionLevel = -1);

  // Primary rendering loop
  static void renderPasses(const QueryRendererContext& ctx,
                           const std::set<GpuId>& usedGpus,
                           PerPassGpuCBFunc perPassGpuCB,
                           PassCompleteCBFunc passCompleteCB);

  // Composite images from a distributed renderer. Expects a valid distributed compositor
  PngData compositeRenderDataToPng(const std::vector<RawRenderData>& buffers,
                                   int compressionLevel);

  //
  // Hit testing
  //
  HitInfo getIdAt(size_t x, size_t y, size_t pixelRadius = 0);
  std::string getVegaTableNameFromIndex(const int8_t dataId) const;
  QueryDataTableBaseType getVegaTableTypeWithTableId(const TableId tableId) const;

  // called by LeafAggregator.cpp - should be using QRC?
  size_t getNumTotalMarks() const;
  size_t getNumAggRenderableMarks() const;
  size_t getNumSoloAggRenderableMarks() const;

  AggDataMap getAggDataMapAndClearOpp() const;
  void setAggDataMap(const AggDataMap& mergedData);

  // Vega serialization
  std::string serializeToVega() const;

 private:
  // Rendered 'scene' for this render session. This should be safely removable.
  QueryRendererContextUqPtr ctx_;

  void clearAll(bool preserveDimensions = false);

  void initFromJSON(const std::string& configJSON, bool forceUpdate = false);
  void resizeFramebuffers(int width, int height);

  void releaseLineOrPolyBuffers();

  void render(const std::set<GpuId>& usedGpus);

  QueryFramebuffer* runAntialiasingPass(RootPerGpuData* gpuData,
                                        QueryFramebuffer& rndrFbo);
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERER_H_
