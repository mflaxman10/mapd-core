#ifndef QUERYRENDERER_QUERYRENDERCOMPOSITOR_H_
#define QUERYRENDERER_QUERYRENDERCOMPOSITOR_H_

#include "../Scales/Types.h"
#include "../Types.h"
#include "QueryFramebuffer.h"
#include "Types.h"

#include <GfxDriver/RenderError.h>

#include <memory>
#include <unordered_set>

namespace CudaMgr_Namespace {
class CudaMgr;
}

namespace QueryRenderer {

class QueryRenderCompositor;
class QueryRenderer;

namespace Impl {

class QueryRenderCompositorImpl {
 public:
  virtual ~QueryRenderCompositorImpl() {}

  size_t getWidth() const {
    CHECK(_framebufferPtr);
    return _framebufferPtr->getWidth();
  }

  size_t getHeight() const {
    CHECK(_framebufferPtr);
    return _framebufferPtr->getHeight();
  }

  size_t getNumSamples() const {
    CHECK(_framebufferPtr);
    return _framebufferPtr->getNumSamples();
  }

  bool doHitTest() const {
    CHECK(_framebufferPtr);
    return _framebufferPtr->doHitTest();
  }

  bool doDepthTest() const {
    CHECK(_framebufferPtr);
    return _framebufferPtr->doDepthTest();
  }

  bool doStencil() const {
    CHECK(_framebufferPtr);
    return _framebufferPtr->doStencil();
  }

  const ::GfxDriver::DeviceContext& getDeviceContext() const {
    CHECK(_framebufferPtr);
    return _framebufferPtr->getDeviceContext();
  }

  QueryFramebuffer* getFramebuffer() const { return _framebufferPtr.get(); }

  std::shared_ptr<unsigned char> readColorBuffer(size_t startx = 0,
                                                 size_t starty = 0,
                                                 int width = -1,
                                                 int height = -1) {
    CHECK(_framebufferPtr);
    return _framebufferPtr->readColorBuffer(startx, starty, width, height);
  }

  std::shared_ptr<unsigned int> readRowIdBuffer(const bool leastSignificantBits = true,
                                                size_t startx = 0,
                                                size_t starty = 0,
                                                int width = -1,
                                                int height = -1) {
    CHECK(_framebufferPtr);
    return _framebufferPtr->readRowIdBuffer(
        leastSignificantBits, startx, starty, width, height);
  }

  std::shared_ptr<int> readTableIdBuffer(size_t startx = 0,
                                         size_t starty = 0,
                                         int width = -1,
                                         int height = -1) {
    CHECK(_framebufferPtr);
    return _framebufferPtr->readTableIdBuffer(startx, starty, width, height);
  }

  void copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                            const bool leastSignificantBits) {
    CHECK(_framebufferPtr);
    _framebufferPtr->copyRowIdBufferToPbo(pbo, leastSignificantBits);
  }

  void copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo) {
    CHECK(_framebufferPtr);
    _framebufferPtr->copyTableIdBufferToPbo(pbo);
  }

  virtual ::GfxDriver::Texture2d* createFboTexture2d(
      const std::string& resourceTrackingString,
      const ::GfxDriver::DeviceContext& deviceContext,
      FboAttachment texType) = 0;

  virtual void registerAccumulatorTexture(::GfxDriver::Texture2d* tex,
                                          size_t accumIdx,
                                          size_t numTexturesInArray) = 0;

  virtual void unregisterAccumulatorTexture(const ::GfxDriver::Texture2d* tex,
                                            size_t accumIdx) = 0;

  virtual void unregisterAllAccumulatorTextures() = 0;

  void resize(size_t width, size_t height) {
    CHECK(_framebufferPtr);
    _resizeImpl(width, height);
    _framebufferPtr->resize(width, height);
  }

  virtual void render(const QueryRendererContext& ctx,
                      const std::set<GpuId>& usedGpus,
                      PerPassGpuCBFunc perPassGpuOverrideCB,
                      PassCompleteCBFunc passCompleteOverrideCB) = 0;

  virtual ::GfxDriver::Texture2dArray* getAccumulationTextureArrayPtr() = 0;

 protected:
  QueryRenderCompositorImpl(const GlobalRenderContext& globalContext,
                            const CudaMgr_Namespace::CudaMgr* cudaMgr,
                            const GfxDriver::DeviceContext& deviceContext,
                            const size_t width,
                            const size_t height,
                            const size_t numSamples,
                            const bool doHitTest,
                            const bool doDepthTest,
                            const bool doStencil)
      : global_context_(globalContext), _framebufferPtr(nullptr) {
    _framebufferPtr = std::make_shared<QueryFramebuffer>(
        deviceContext, width, height, doHitTest, doDepthTest, doStencil, numSamples);
  }
  const GlobalRenderContext& global_context_;
  QueryFramebufferShPtr _framebufferPtr;

  virtual void _resizeImpl(size_t width, size_t height) = 0;

  friend class QueryRenderCompositor;
};

}  //  namespace Impl

class QueryRenderCompositor {
 public:
  QueryRenderCompositor(const GlobalRenderContext& globalContext,
                        const CudaMgr_Namespace::CudaMgr* cudaMgr,
                        const ::GfxDriver::DeviceContext& deviceContext,
                        const size_t width,
                        const size_t height,
                        const size_t numSamples,
                        const bool doHitTest,
                        const bool doDepthTest,
                        const bool doStencil);

  ~QueryRenderCompositor();

  size_t getWidth() const;
  size_t getHeight() const;
  size_t getNumSamples() const;
  bool doHitTest() const;
  bool doDepthTest() const;
  bool doStencil() const;
  const ::GfxDriver::DeviceContext& getDeviceContext() const;
  QueryFramebuffer* getFramebuffer() const;

  void resize(size_t width, size_t height);

  QueryFramebuffer* render(const QueryRendererContext& ctx,
                           const std::set<GpuId>& usedGpus,
                           PerPassGpuCBFunc perPassGpuOverrideCB = nullptr,
                           PassCompleteCBFunc passCompleteOverrideCB = nullptr);

  std::shared_ptr<unsigned char> readColorBuffer(size_t startx = 0,
                                                 size_t starty = 0,
                                                 int width = -1,
                                                 int height = -1);

  std::shared_ptr<unsigned int> readRowIdBuffer(const bool leastSignificantBits = true,
                                                size_t startx = 0,
                                                size_t starty = 0,
                                                int width = -1,
                                                int height = -1);

  std::shared_ptr<int> readTableIdBuffer(size_t startx = 0,
                                         size_t starty = 0,
                                         int width = -1,
                                         int height = -1);

  void copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                            const bool leastSignificantBits = true);
  void copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo);

  ::GfxDriver::Texture2d* createFboTexture2d(const std::string& resourceTrackingString,
                                             const ::GfxDriver::DeviceContext& deviceCtx,
                                             FboAttachment texType);

  void registerAccumulatorTexture(::GfxDriver::Texture2d* tex,
                                  size_t accumIdx,
                                  size_t numTexturesInArray);

  void unregisterAccumulatorTexture(const ::GfxDriver::Texture2d* tex, size_t accumIdx);
  void unregisterAllAccumulatorTextures();

  ::GfxDriver::Texture2dArray* getAccumulationTextureArrayPtr();

 private:
  std::unique_ptr<Impl::QueryRenderCompositorImpl> _implPtr;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERCOMPOSITOR_H_
