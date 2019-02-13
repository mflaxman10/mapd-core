#ifndef QUERYRENDERER_QUERYRENDERER_H_
#define QUERYRENDERER_QUERYRENDERER_H_

#include "Data/Types.h"
#include "GfxDriver/Types.h"
#include "Interop/Types.h"
#include "Marks/Types.h"
#include "Projections/Types.h"
#include "RenderSession.h"
#include "RootCache.h"
#include "Scales/Types.h"
#include "Types.h"

#include "Rendering/QueryIdMapPixelBuffer.h"
#include "Rendering/QueryRenderCompositor.h"
#include "Utils/RapidJSONUtils.h"

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <GfxDriver/Objects/Array2d.h>
#include <GfxDriver/ShaderCompiler/Types.h>

#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

class Executor;

namespace QueryRenderer {

class QueryRenderer {
 public:
  explicit QueryRenderer(CudaMgr_Namespace::CudaMgr* cudaMgr,
                         const RenderSession* render_session,
                         RootCache& qrmGpuCache,
                         ::GfxDriver::ShaderCompiler::BuilderShPtr shaderBuilder,
                         const bool doHitTest = false,
                         const bool doDepthTest = false) noexcept;
  ~QueryRenderer();

  // Context
  const QueryRendererContext& getContext() const { return *_ctx; }
  QueryRendererContext& getContextNonConst() { return *_ctx; }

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

  static void renderPasses(const RootPerGpuDataMap& qrmPerGpuData,
                           const QueryRendererContext& ctx,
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
  std::string getVegaMetaData() const;

 private:
  QueryRendererContextUqPtr _ctx;

  // Id buffers for hit-testing
  GpuId _pboGpu;
  QueryIdMapPixelBufferUIntShPtr _pbo1A;  // need a pbo for each of the id buffers
  QueryIdMapPixelBufferUIntWkPtr _pbo1Awk;
  QueryIdMapPixelBufferUIntShPtr
      _pbo1B;  // The row id is a 64-bit int, so its packed into 2 32-bit textures
  QueryIdMapPixelBufferUIntWkPtr _pbo1Bwk;
  QueryIdMapPixelBufferIntShPtr _pbo2;  // id buffers - this is for the table id
  QueryIdMapPixelBufferIntWkPtr _pbo2wk;

  using Array2dui = ::GfxDriver::Objects::Array2d<uint32_t>;
  using Array2di = ::GfxDriver::Objects::Array2d<int32_t>;

  bool _idPixelsDirty;
  std::shared_ptr<Array2dui> _id1APixels;
  std::shared_ptr<Array2dui> _id1BPixels;
  std::shared_ptr<Array2di> _id2Pixels;

  void _clearAll(bool preserveDimensions = false);

  void _initFromJSON(const std::string& configJSON, bool forceUpdate = false);
  void _resizeFramebuffers(int width, int height);

  void _update();
  void _createPbo(const std::set<GpuId>& usedGpus,
                  int width = -1,
                  int height = -1,
                  bool makeContextInactive = false);
  void _releasePbo(bool makeContextInactive = false);
  void _updatePbo();

  void _releaseLineOrPolyBuffers();

  void _render(const std::set<GpuId>& usedGpus,
               const bool inactivateDeviceOnThread = true);

  bool _updateIdBuffers();
  std::tuple<std::shared_ptr<Array2dui>,
             std::shared_ptr<Array2dui>,
             std::shared_ptr<Array2di>>
  _getIdBuffers();

  QueryFramebuffer* _runAntialiasingPass(const RootPerGpuDataUqPtr& gpuData,
                                         QueryFramebuffer& rndrFbo);

  friend class QueryRendererContext;
  friend class QueryRenderCompositor;
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERER_H_
