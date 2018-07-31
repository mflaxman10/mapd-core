#ifndef QUERYRENDERER_QUERYACCUMTXPOOL_H_
#define QUERYRENDERER_QUERYACCUMTXPOOL_H_

#include "../Utils/TimeUtils.h"
#include "Types.h"

#include <Rendering/Renderer/GL/Resources/Types.h>
#include <Rendering/Renderer/GL/Types.h>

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
  static const size_t maxTextures;

  QueryAccumTxPool(::Rendering::GL::GLRendererShPtr& renderer,
                   QueryRenderCompositorShPtr compositorPtr);
  ~QueryAccumTxPool();

  ::Rendering::GL::Resources::GLTexture2dShPtr getInactiveAccumTx(size_t width,
                                                                  size_t height);
  std::vector<::Rendering::GL::Resources::GLTexture2dShPtr>
  getInactiveAccumTx(size_t width, size_t height, size_t numTextures);

  void setAccumTxInactive(::Rendering::GL::Resources::GLTexture2dShPtr& tx);
  void setAccumTxInactive(
      const std::vector<::Rendering::GL::Resources::GLTexture2dShPtr>& txs);

  std::pair<::Rendering::GL::Resources::GLTexture2dShPtr, RenderAccumStats>
  getInactiveExtentsTx(::Rendering::GL::Resources::GLTexture2dShPtr& tx,
                       const bool calcStdDev = false);
  std::pair<::Rendering::GL::Resources::GLTexture2dShPtr, RenderAccumStats>
  getInactiveExtentsTx(const ::Rendering::GL::Resources::GLTexture2dArrayShPtr& txArray,
                       const bool calcStdDev = false);
  void setExtentsTxInactive(::Rendering::GL::Resources::GLTexture2dShPtr& tx);

  void resize(size_t width, size_t height);

 private:
  void _createTx(::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                 size_t width,
                 size_t height,
                 size_t idx,
                 size_t numTextures);
  void _initialize(size_t width, size_t height, size_t numTextures);
  void _cleanupUnusedTxs();
  RenderAccumStats _runExtentsPass(
      ::Rendering::GL::GLRendererShPtr& renderer,
      ::Rendering::GL::Resources::GLTexture2dShPtr& extentTx,
      const ::Rendering::GL::Resources::GLTexture2dShPtr& tx,
      const ::Rendering::GL::Resources::GLTexture2dArrayShPtr& txArray,
      bool calcStdDev);
  std::pair<::Rendering::GL::Resources::GLTexture2dShPtr, RenderAccumStats>
  _getInactiveExtentsTxInternal(
      const ::Rendering::GL::Resources::GLTexture2dShPtr& tx,
      const ::Rendering::GL::Resources::GLTexture2dArrayShPtr& txArray,
      const bool calcStdDev);

  struct TxContainer {
    ::Rendering::GL::Resources::GLTexture2dShPtr tx;
    std::chrono::milliseconds lastUsedTime;

    TxContainer(const ::Rendering::GL::Resources::GLTexture2dShPtr& tx) : tx(tx) {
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

    AccumTxContainer(const ::Rendering::GL::Resources::GLTexture2dShPtr& tx, size_t idx)
        : TxContainer(tx), accumTxIdx(idx) {
      lastUsedTime = getCurrentTimeMS();
    }
  };

  static bool containerCmp(const AccumTxContainer* a, const AccumTxContainer* b);

  // TODO(croot): make the extents texture a 1D texture
  ::Rendering::GL::Resources::GLPixelBuffer2dShPtr clearExtentsPboPtr;
  ::Rendering::GL::Resources::GLTexture2dShPtr extentsTexturePtr;
  ::Rendering::GL::Resources::GLShaderShPtr extentsShaderPtr;
  ::Rendering::GL::Resources::GLShaderShPtr extentsArrShaderPtr;
  ::Rendering::GL::Resources::GLShaderShPtr stdDevShaderPtr;
  ::Rendering::GL::Resources::GLShaderShPtr stdDevArrShaderPtr;

  ::Rendering::GL::Resources::GLPixelBuffer2dShPtr clearPboPtr;
  ::Rendering::GL::Resources::GLVertexBufferShPtr rectvbo;
  ::Rendering::GL::Resources::GLVertexArrayShPtr vao;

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
          ::boost::multi_index::member<TxContainer,
                                       ::Rendering::GL::Resources::GLTexture2dShPtr,
                                       &TxContainer::tx>>>>
      TxMap;

  ::Rendering::GL::GLRendererWkPtr _rendererPtr;
  QueryRenderCompositorShPtr _compositorPtr;
  TxMap _accumTxMap;
  std::multiset<const AccumTxContainer*,
                std::function<bool(const AccumTxContainer*, const AccumTxContainer*)>>
      _inactiveAccumTxQueue;

  TxMap _extentTxMap;
  std::list<::Rendering::GL::Resources::GLTexture2dShPtr> _inactiveExtentTxQueue;
  std::mutex _poolMtx;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYACCUMTXPOOL_H_
