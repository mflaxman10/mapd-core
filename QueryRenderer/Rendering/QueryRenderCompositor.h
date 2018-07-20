#ifndef QUERYRENDERER_QUERYRENDERCOMPOSITOR_H_
#define QUERYRENDERER_QUERYRENDERCOMPOSITOR_H_

#include <Rendering/RenderError.h>
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/Resources/Types.h>
#include <Rendering/Renderer/GL/Types.h>
#include <Rendering/Types.h>
#include <memory>
#include <unordered_set>
#include "../Scales/Types.h"
#include "../Types.h"
#include "QueryFramebuffer.h"
#include "Types.h"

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

  ::Rendering::Renderer* getRenderer() {
    CHECK(_framebufferPtr);
    return _framebufferPtr->getRenderer();
  }

  ::Rendering::GL::GLRenderer* getGLRenderer() {
    CHECK(_framebufferPtr);
    return _framebufferPtr->getGLRenderer();
  }

  QueryFramebufferShPtr getFramebuffer() { return _framebufferPtr; }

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

  virtual ::Rendering::GL::Resources::GLTexture2dShPtr createFboTexture2d(
      ::Rendering::GL::GLRenderer* renderer,
      FboColorBuffer texType) = 0;

  virtual ::Rendering::GL::Resources::GLRenderbufferShPtr createFboRenderbuffer(
      ::Rendering::GL::GLRenderer* renderer,
      FboRenderBuffer rboType) = 0;

  virtual void registerAccumulatorTexture(
      ::Rendering::GL::Resources::GLTexture2dShPtr& tex,
      size_t accumIdx,
      size_t numTexturesInArray) = 0;

  virtual void unregisterAccumulatorTexture(
      const ::Rendering::GL::Resources::GLTexture2dShPtr& tex,
      size_t accumIdx) = 0;

  virtual void unregisterAllAccumulatorTextures() = 0;

  void resize(size_t width, size_t height) {
    CHECK(_framebufferPtr);
    _resizeImpl(width, height);
    _framebufferPtr->resize(width, height);
  }

  virtual void render(QueryRenderer* queryRenderer,
                      const std::set<GpuId>& usedGpus,
                      PerPassGpuCBFunc perPassGpuOverrideCB,
                      PassCompleteCBFunc passCompleteOverrideCB) = 0;

  virtual ::Rendering::GL::Resources::GLTexture2dArrayShPtr
  getAccumulationTextureArrayPtr() = 0;

 protected:
  QueryRenderCompositorImpl(QueryRenderManager* prnt,
                            ::Rendering::RendererShPtr rendererPtr,
                            const size_t width,
                            const size_t height,
                            const size_t numSamples,
                            const bool doHitTest,
                            const bool doDepthTest,
                            const bool doStencil)
      : _renderManager(prnt), _framebufferPtr(nullptr) {
    CHECK(rendererPtr);
    ::Rendering::GL::GLRenderer* renderer =
        dynamic_cast<::Rendering::GL::GLRenderer*>(rendererPtr.get());
    CHECK(renderer);
    _framebufferPtr.reset(new QueryFramebuffer(
        renderer, width, height, doHitTest, doDepthTest, doStencil, numSamples));
  }
  QueryRenderManager* _renderManager;
  QueryFramebufferShPtr _framebufferPtr;

  virtual void _resizeImpl(size_t width, size_t height) = 0;

  friend class QueryRenderCompositor;
};

}  //  namespace Impl

class QueryRenderCompositor {
 public:
  ~QueryRenderCompositor();

  size_t getWidth() const;
  size_t getHeight() const;
  size_t getNumSamples() const;
  bool doHitTest() const;
  bool doDepthTest() const;
  bool doStencil() const;
  ::Rendering::Renderer* getRenderer();
  ::Rendering::GL::GLRenderer* getGLRenderer();
  QueryFramebufferShPtr getFramebuffer();

  void resize(size_t width, size_t height);

  QueryFramebufferShPtr render(QueryRenderer* queryRenderer,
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

  ::Rendering::GL::Resources::GLTexture2dShPtr createFboTexture2d(
      ::Rendering::GL::GLRenderer* renderer,
      FboColorBuffer texType);

  ::Rendering::GL::Resources::GLRenderbufferShPtr createFboRenderbuffer(
      ::Rendering::GL::GLRenderer* renderer,
      FboRenderBuffer rboType);

  void registerAccumulatorTexture(::Rendering::GL::Resources::GLTexture2dShPtr& tex,
                                  size_t accumIdx,
                                  size_t numTexturesInArray);

  void unregisterAccumulatorTexture(
      const ::Rendering::GL::Resources::GLTexture2dShPtr& tex,
      size_t accumIdx);
  void unregisterAllAccumulatorTextures();

  ::Rendering::GL::Resources::GLTexture2dArrayShPtr getAccumulationTextureArrayPtr();

 private:
  QueryRenderCompositor(QueryRenderManager* prnt,
                        ::Rendering::RendererShPtr& rendererPtr,
                        const size_t width,
                        const size_t height,
                        const size_t numSamples,
                        const bool doHitTest,
                        const bool doDepthTest,
                        const bool doStencil,
                        const bool supportsInt64);

  std::unique_ptr<Impl::QueryRenderCompositorImpl> _implPtr;

  bool _doHitTest, _doDepthTest;

  friend class ::QueryRenderer::QueryRenderManager;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERCOMPOSITOR_H_
