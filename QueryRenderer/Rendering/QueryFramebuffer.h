#ifndef QUERYRENDERER_QUERYFRAMEBUFFER_H_
#define QUERYRENDERER_QUERYFRAMEBUFFER_H_

#include <Rendering/Renderer.h>
#include <Rendering/Renderer/GL/Resources/Enums.h>
#include <Rendering/Renderer/GL/Resources/Types.h>
#include <Rendering/Renderer/GL/Types.h>
#include <glbinding/gl/types.h>
#include "Types.h"

namespace QueryRenderer {

class QueryRenderCompositor;

enum class FboColorBuffer {
  COLOR_BUFFER = 0,
  ID1A_BUFFER,
  ID1B_BUFFER,
  ID2_BUFFER,
  MAX_TEXTURE_BUFFERS = ID2_BUFFER
};
enum class FboRenderBuffer {
  DEPTH_BUFFER = 0,
  DEPTH_AND_STENCIL_BUFFER,
  MAX_RENDER_BUFFERS = DEPTH_AND_STENCIL_BUFFER
};

///////////////////////////////////////////////////////////////////////
/**
 * QueryFramebuffer
 *  Class used for managing framebuffers for backend rendering of
 *  database queries.
 */

class QueryFramebuffer {
 public:
  QueryFramebuffer(::Rendering::GL::GLRenderer* renderer,
                   int width,
                   int height,
                   bool doHitTest = false,
                   bool doDepthTest = false,
                   bool doStencil = false,
                   size_t numSamples = 1,
                   const bool useInt64Id = true);

  QueryFramebuffer(QueryRenderCompositor* compositor,
                   ::Rendering::GL::GLRenderer* renderer,
                   const bool useInt64Id = true,
                   const bool* overrideDepth = nullptr,
                   const bool* overrideStencil = nullptr);
  ~QueryFramebuffer();

  void resize(int width, int height);

  std::pair<std::vector<gl::GLenum>, std::vector<gl::GLenum>>
  getEnabledDisabledAttachments() const;
  void bindToRenderer(::Rendering::GL::GLRenderer* renderer,
                      ::Rendering::GL::Resources::FboBind bindType =
                          ::Rendering::GL::Resources::FboBind::READ_AND_DRAW);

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
  std::shared_ptr<float> readDepthBuffer(size_t startx = 0,
                                         size_t starty = 0,
                                         int width = -1,
                                         int height = -1);

  void blitToFramebuffer(QueryFramebuffer& dstFboPtr,
                         const size_t startx,
                         const size_t starty,
                         const size_t width,
                         const size_t height,
                         const bool doColor = true,
                         const bool doHit = true,
                         const bool doDepth = true);

  void copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                            const bool leastSignificantBits = true);
  void copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo);

  size_t getWidth() const;
  size_t getHeight() const;
  size_t getNumSamples() const;
  bool doHitTest() const { return _doHitTest; }
  bool doDepthTest() const { return _doDepthTest; }
  bool doStencil() const { return _doStencil; }

  void setHitTest(bool doHitTest);
  void setDepthTest(bool doDepthTest);

  ::Rendering::Renderer* getRenderer();
  ::Rendering::GL::GLRenderer* getGLRenderer();

  ::Rendering::GL::Resources::GLFramebufferShPtr getGLFramebuffer() const { return _fbo; }
  ::Rendering::GL::Resources::GLTexture2dShPtr getGLTexture2d(
      FboColorBuffer texType) const;
  ::Rendering::GL::Resources::GLRenderbufferShPtr getGLRenderbuffer(
      FboRenderBuffer rboType) const;

  gl::GLuint getId(FboColorBuffer buffer);
  gl::GLuint getId(FboRenderBuffer buffer);

  static ::Rendering::GL::Resources::GLTexture2dShPtr createFboTexture2d(
      ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
      FboColorBuffer texType,
      size_t width,
      size_t height,
      size_t numSamples);

  static ::Rendering::GL::Resources::GLRenderbufferShPtr createFboRenderbuffer(
      ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
      FboRenderBuffer rboType,
      size_t width,
      size_t height,
      size_t numSamples);

 private:
  bool _defaultDoHitTest, _defaultDoDepthTest, _defaultDoStencil;
  bool _doHitTest, _doDepthTest, _doStencil;

  ::Rendering::GL::Resources::GLTexture2dShPtr _rgbaTex;
  ::Rendering::GL::Resources::GLTexture2dShPtr _idTex1A;
  ::Rendering::GL::Resources::GLTexture2dShPtr _idTex1B;
  ::Rendering::GL::Resources::GLTexture2dShPtr _idTex2;
  ::Rendering::GL::Resources::GLRenderbufferShPtr _rbo;
  ::Rendering::GL::Resources::GLFramebufferShPtr _fbo;

  void _init(::Rendering::GL::GLRenderer* renderer,
             int width,
             int height,
             size_t numSamples,
             const bool useInt64Id);
  void _init(QueryRenderCompositor* compositor,
             ::Rendering::GL::GLRenderer* renderer,
             const bool useInt64Id);
};

typedef std::unique_ptr<QueryFramebuffer> QueryFramebufferUqPtr;
typedef std::shared_ptr<QueryFramebuffer> QueryFramebufferShPtr;
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYFRAMEBUFFER_H_
