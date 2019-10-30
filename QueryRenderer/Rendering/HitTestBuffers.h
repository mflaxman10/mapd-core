#ifndef QUERYRENDERER_HIT_TEST_BUFFERS_H_
#define QUERYRENDERER_HIT_TEST_BUFFERS_H_

#include <set>
#include "GfxDriver/Objects/Array2d.h"
#include "QueryRenderer/Interface/TableTypes.h"
#include "QueryRenderer/Types.h"
#include "Types.h"

namespace QueryRenderer {

class QueryRendererContext;
class QueryFramebuffer;

struct HitInfo {
  TableId tableId = 0;
  uint64_t rowId = 0;
  uint8_t vegaDataId = 0;
  int16_t nodeIdx = 0;  // stores the node index in a distributed server setup
};

class HitTestBuffers {
 public:
  explicit HitTestBuffers(const QueryRendererContext& ctx);
  ~HitTestBuffers();

  void updateFromFramebuffer(QueryFramebuffer& fbo);
  HitInfo getIdAt(uint32_t x, uint32_t y, uint32_t pixelRadius);

  // PBO management
  void createPbo(const std::set<GpuId>& usedGpus, int width = -1, int height = -1);
  void releasePbo();
  void validatePbo();

  // Cpu buffers
  inline void setCpuCacheDirty() { id_pixels_dirty_ = true; }
  void resetCpuCache();

  void resize(uint32_t width, uint32_t height);

  HitTestBuffers() = delete;
  HitTestBuffers(const HitTestBuffers&) = delete;
  HitTestBuffers& operator=(const HitTestBuffers&) = delete;

 private:
  bool updateCpuCache();

  // parent QueryRendererContext
  const QueryRendererContext& ctx_;

  // Id buffers for hit-testing for this render session
  GpuId pbo_gpu_;
  // The row id is a 64-bit int, so its packed into 2 32-bit textures
  QueryIdMapPixelBufferUIntShPtr pbo_1a_;
  QueryIdMapPixelBufferUIntWkPtr pbo_1a_wk_;
  QueryIdMapPixelBufferUIntShPtr pbo_1b_;
  QueryIdMapPixelBufferUIntWkPtr pbo_1b_wk_;
  // Table id buffers
  QueryIdMapPixelBufferIntShPtr pbo_2_;
  QueryIdMapPixelBufferIntWkPtr pbo_2_wk_;

  using Array2dui = ::GfxDriver::Objects::Array2d<uint32_t>;
  using Array2di = ::GfxDriver::Objects::Array2d<int32_t>;

  bool id_pixels_dirty_;

  std::unique_ptr<Array2dui> id_1a_pixels_;
  std::unique_ptr<Array2dui> id_1b_pixels_;
  std::unique_ptr<Array2di> id_2_pixels_;
};

using HitTestBuffersUqPtr = std::unique_ptr<HitTestBuffers>;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_HIT_TEST_BUFFERS_H_
