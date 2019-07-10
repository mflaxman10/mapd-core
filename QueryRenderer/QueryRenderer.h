#ifndef QUERYRENDERER_QUERYRENDERER_H_
#define QUERYRENDERER_QUERYRENDERER_H_

#include "PerGpuData.h"
#include "RenderQueryExecuteTypes.h"
#include "Types.h"

#include "Rendering/QueryIdMapPixelBuffer.h"

#include <GfxDriver/Objects/Array2d.h>
#include <GfxDriver/ShaderCompiler/Types.h>

#include <set>
#include <string>
#include <vector>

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

  // Context
  const QueryRendererContext& getContext() const { return *ctx_; }
  QueryRendererContext& getContextNonConst() { return *ctx_; }

  // Resizes framebuffers and hit test buffers.
  // TODO(scb): argument to be made for QRC owning the public API
  // for this function.
  void setWidthHeight(size_t width, size_t height);

  void setJSONConfig(const std::string& configJSON, bool forceUpdate = false);

  //
  // Executor interaction
  //
  void updateResultsPostQuery(Executor* executor);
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
  void render(bool inactivateRendererOnThread = true);
  RawRenderData renderRawData();
  PngData renderToPng(int compressionLevel = -1);
  PngData compositeRenderDataToPng(const std::vector<RawRenderData>& buffers,
                                   int compressionLevel);

  static void renderPasses(const QueryRendererContext& ctx,
                           const std::set<GpuId>& usedGpus,
                           PerPassGpuCBFunc perPassGpuCB,
                           PassCompleteCBFunc passCompleteCB);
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

  // Id buffers for hit-testing for this render session
  // TODO(scb): Factor this out into a wrapper in QueryRendererContext
  GpuId pbo_gpu_;
  QueryIdMapPixelBufferUIntShPtr pbo_1a_;  // need a pbo for each of the id buffers
  QueryIdMapPixelBufferUIntWkPtr pbo_1a_wk_;
  QueryIdMapPixelBufferUIntShPtr
      pbo_1b_;  // The row id is a 64-bit int, so its packed into 2 32-bit textures
  QueryIdMapPixelBufferUIntWkPtr pbo_1b_wk_;
  QueryIdMapPixelBufferIntShPtr pbo_2_;  // id buffers - this is for the table id
  QueryIdMapPixelBufferIntWkPtr pbo_2_wk_;

  using Array2dui = ::GfxDriver::Objects::Array2d<uint32_t>;
  using Array2di = ::GfxDriver::Objects::Array2d<int32_t>;

  bool id_pixels_dirty_;
  std::shared_ptr<Array2dui> id_1a_pixels_;
  std::shared_ptr<Array2dui> id_1b_pixels_;
  std::shared_ptr<Array2di> id_2_pixels_;

  void clearAll(bool preserveDimensions = false);

  void initFromJSON(const std::string& configJSON, bool forceUpdate = false);
  void resizeFramebuffers(int width, int height);

  void update();
  void createPbo(const std::set<GpuId>& usedGpus,
                 int width = -1,
                 int height = -1,
                 bool makeContextInactive = false);
  void releasePbo(bool makeContextInactive = false);
  void updatePbo();

  void releaseLineOrPolyBuffers();

  void render(const std::set<GpuId>& usedGpus,
              const bool inactivateDeviceOnThread = true);

  bool updateIdBuffers();

  QueryFramebuffer* runAntialiasingPass(RootPerGpuData* gpuData,
                                        QueryFramebuffer& rndrFbo);

  RootPerGpuData* getPerGpuData(const ::QueryRenderer::GpuId);

  friend class QueryRendererContext;
  friend class QueryRenderCompositor;
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERER_H_
