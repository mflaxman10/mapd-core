#ifndef QUERYRENDERER_QUERYACCUMTXPOOL_H_
#define QUERYRENDERER_QUERYACCUMTXPOOL_H_

#include "../Utils/TimeUtils.h"
#include "Types.h"

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <GfxDriver/Drivers/GL/Types.h>

#include <GfxDriver/ShaderCompiler/Types.h>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index_container.hpp>

#include <mutex>
#include <set>

namespace QueryRenderer {

// TODO(croot): may need to templatize this when floating-pt
// atomics are supported
struct RenderAccumStats {
  unsigned int min;
  unsigned int max;
  unsigned int count;
  unsigned int numpixels;
  unsigned int sqdiffsum;
  double avg;
  double variance;
  double stddev;

  RenderAccumStats()
      : min(0)
      , max(0)
      , count(0)
      , numpixels(0)
      , sqdiffsum(0)
      , avg(0)
      , variance(0)
      , stddev(0) {}
  RenderAccumStats(const std::array<unsigned int, 5>& statsarray)
      : min(statsarray[0])
      , max(statsarray[1])
      , count(statsarray[2])
      , numpixels(statsarray[3])
      , sqdiffsum(statsarray[4])
      , avg(numpixels > 0 ? double(count) / double(numpixels) : 0)
      , variance(numpixels > 0 ? double(sqdiffsum) / double(numpixels) : 0)
      , stddev(std::sqrt(variance)) {}
};

class QueryAccumTxPool {
 public:
  static const uint32_t maxTextures;

  QueryAccumTxPool(const size_t start_tx_width,
                   const size_t start_tx_height,
                   const ::GfxDriver::DeviceContext& deviceContext,
                   QueryRenderCompositor* compositorPtr,
                   ::GfxDriver::ShaderCompiler::ShaderManager& shaderMgr);
  ~QueryAccumTxPool();

  ::GfxDriver::GL::GLTexture2dShPtr getInactiveAccumTx(uint32_t width, uint32_t height);
  std::vector<::GfxDriver::GL::GLTexture2dShPtr> getInactiveAccumTx(uint32_t width,
                                                                    uint32_t height,
                                                                    uint32_t numTextures);

  void setAccumTxInactive(::GfxDriver::GL::GLTexture2dShPtr& tx);
  void setAccumTxInactive(const std::vector<::GfxDriver::GL::GLTexture2dShPtr>& txs);

  std::pair<::GfxDriver::GL::GLTexture2dShPtr, RenderAccumStats> getInactiveExtentsTx(
      ::GfxDriver::GL::GLTexture2dShPtr& tx,
      const bool calcStdDev = false);
  std::pair<::GfxDriver::GL::GLTexture2dShPtr, RenderAccumStats> getInactiveExtentsTx(
      const ::GfxDriver::GL::GLTexture2dArrayShPtr& txArray,
      const bool calcStdDev = false);
  void setExtentsTxInactive(::GfxDriver::GL::GLTexture2dShPtr& tx);

  void resize(uint32_t width, uint32_t height);

 private:
  void _createTx(uint32_t width, uint32_t height, uint32_t idx, uint32_t numTextures);
  void _initialize(const uint32_t numTextures);
  void _cleanupUnusedTxs();
  RenderAccumStats _runExtentsPass(::GfxDriver::GL::GLTexture2dShPtr& extentTx,
                                   const ::GfxDriver::GL::GLTexture2dShPtr& tx,
                                   const ::GfxDriver::GL::GLTexture2dArrayShPtr& txArray,
                                   bool calcStdDev);
  void _buildStdDevShader(const ::GfxDriver::GL::GLTexture2d* tx);
  void _buildStdDevShader(const ::GfxDriver::GL::GLTexture2dArray* txArray);
  std::pair<::GfxDriver::GL::GLTexture2dShPtr, RenderAccumStats>
  _getInactiveExtentsTxInternal(const ::GfxDriver::GL::GLTexture2dShPtr& tx,
                                const ::GfxDriver::GL::GLTexture2dArrayShPtr& txArray,
                                const bool calcStdDev);

  struct TxContainer {
    ::GfxDriver::GL::GLTexture2dShPtr tx;
    std::chrono::milliseconds lastUsedTime;

    TxContainer(const ::GfxDriver::GL::GLTexture2dShPtr& tx) : tx(tx) {
      lastUsedTime = getCurrentTimeMS();
    }
    virtual ~TxContainer() {}
  };

  struct AccumTxContainer : public TxContainer {
    // textures needs to stay aligned with the
    // compositor's copies. This alignment is
    // done with this index, which is provided after
    // the texture is registered with the compositor
    size_t accumTxIdx;

    AccumTxContainer(const ::GfxDriver::GL::GLTexture2dShPtr& tx, size_t idx)
        : TxContainer(tx), accumTxIdx(idx) {
      lastUsedTime = getCurrentTimeMS();
    }
  };

  static bool containerCmp(const AccumTxContainer* a, const AccumTxContainer* b);

  // TODO(croot): make the extents texture a 1D texture
  ::GfxDriver::GL::GLTexture2dShPtr extentsTexturePtr;
  ::GfxDriver::GL::GLShaderShPtr extentsShaderPtr;
  ::GfxDriver::GL::GLShaderShPtr extentsArrShaderPtr;
  ::GfxDriver::GL::GLShaderShPtr stdDevShaderPtr;
  ::GfxDriver::GL::GLShaderShPtr stdDevArrShaderPtr;

  ::GfxDriver::GL::GLVertexBufferShPtr rectvbo;
  ::GfxDriver::GL::GLVertexArrayShPtr vao;

  struct ChangeLastUsedTime {
    ChangeLastUsedTime() : new_time(getCurrentTimeMS()) {}
    void operator()(std::shared_ptr<TxContainer>& container) {
      container->lastUsedTime = new_time;
    }

   private:
    std::chrono::milliseconds new_time;
  };

  typedef ::boost::multi_index_container<
      std::shared_ptr<TxContainer>,
      ::boost::multi_index::indexed_by<::boost::multi_index::hashed_unique<
          ::boost::multi_index::
              member<TxContainer, ::GfxDriver::GL::GLTexture2dShPtr, &TxContainer::tx>>>>
      TxMap;

  size_t _tx_width;
  size_t _tx_height;

  const ::GfxDriver::DeviceContext& _deviceContext;
  ::GfxDriver::GL::GLResourceManager& _rsrcMgr;
  QueryRenderCompositor* _compositorPtr;
  ::GfxDriver::ShaderCompiler::ShaderManager& _shaderMgr;
  TxMap _accumTxMap;
  std::multiset<const AccumTxContainer*,
                std::function<bool(const AccumTxContainer*, const AccumTxContainer*)>>
      _inactiveAccumTxQueue;

  TxMap _extentTxMap;
  std::list<::GfxDriver::GL::GLTexture2dShPtr> _inactiveExtentTxQueue;
  std::mutex _poolMtx;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYACCUMTXPOOL_H_
