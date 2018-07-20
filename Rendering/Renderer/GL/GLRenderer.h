#ifndef RENDERING_GL_GLRENDERER_H_
#define RENDERING_GL_GLRENDERER_H_

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>
#include <cstdint>
#include <mutex>
#include <vector>
#include "../../Objects/Viewport.h"
#include "../../Renderer.h"
#include "../../ShaderCompiler/Types.h"
#include "Resources/Types.h"
#include "State/GLBindState.h"
#include "Types.h"

namespace Rendering {

namespace GL {

class GLRenderer : public Renderer {
 public:
  virtual ~GLRenderer() {}

  void initialize() final;
  void makeActiveOnCurrentThread() final;
  void makeInactive() final;
  bool isActiveOnCurrentThread() final;

  // TODO(croot): add a renderer type enum and get the renderer type?
  bool isGLRenderer() final { return true; }
  GLResourceManagerShPtr getResourceManager() const;
  ShaderCompiler::LibraryShPtr getShaderLibrary() const;

  const GLWindow* getGLWindow() const;
  GLWindow* getGLWindow();
  size_t getGpuId() const;

  const std::set<std::string>& getSupportedExtensions() const;
  bool supportsExtension(const std::string& extStr) const;

  /** State related functions **/

  // TODO(croot): Eventually put in a state machine class
  // that could handle push/pop of state for passes
  // in addition to querying, but for now, just to get things
  // up and running, just do a fixed-function state lookup
  template <typename T>
  T getAttr(const gl::GLenum attrName) {
    typename TypeToGLGetSelector<T>::gltype rtn;
    TypeToGLGetSelector<T>::getFunc(attrName, &rtn);
    return static_cast<T>(rtn);
  }

  template <typename T, int numElems = 1>
  std::array<T, numElems> getAttrv(const gl::GLenum attrName) {
    std::array<typename TypeToGLGetSelector<T>::gltype, numElems> data;
    TypeToGLGetSelector<T>::getFunc(attrName, &data[0]);
    std::array<T, numElems> rtn;
    for (int i = 0; i < numElems; ++i) {
      rtn[i] = static_cast<T>(data[i]);
    }
    return rtn;
  }

  void setClearColor(const Colors::ColorRGBA& color) final;
  void setClearColor(const std::array<float, 4>& color) final;
  void setClearColor(const float r, const float g, const float b, const float a) final;
  void setClearDepth(const float depth) final;

  void clearColorAttachment(const Colors::ColorRGBA& color, int drawBufferId = 0);
  void clearColorAttachment(const std::array<int, 4>& values, int drawBufferId = 0);
  void clearColorAttachment(const std::array<unsigned, 4>& values, int drawBufferId = 0);
  void clearColorAttachment(const std::array<float, 4>& values, int drawBufferId = 0);
  void clearDepthAttachment(const float depth);
  void clearStencilAttachment(const int stencil);
  void clearDepthAndStencil(const float depth, const int stencil);

  void clearColor() final;
  void clearDepth() final;
  void clearAll() final;

  void setColorMask(const bool writeRed,
                    const bool writeGreen,
                    const bool writeBlue,
                    const bool writeAlpha,
                    const int drawBufferId = -1);
  void setDepthMask(const bool writeDepth);

  void setDepthFunc(const gl::GLenum func);

  void setViewport(const int x, const int y, const int width, const int height);
  void setViewport(const Objects::Viewport& viewport);
  Objects::Viewport getViewport() const;

  void enable(const gl::GLenum attr);
  void disable(const gl::GLenum attr);
  void setEnabled(const gl::GLenum attr, const bool enabled);

  void setBlendColor(const Colors::ColorRGBA& color);
  void setBlendColor(const std::array<float, 4>& color);
  void setBlendColor(const float r, const float g, const float b, const float a);
  void setBlendFunc(const gl::GLenum srcFactor,
                    const gl::GLenum dstFactor,
                    const int drawBufferId = -1);
  void setBlendFuncSeparate(const gl::GLenum srcRGB,
                            const gl::GLenum dstRGB,
                            const gl::GLenum srcAlpha,
                            const gl::GLenum dstAlpha,
                            const int drawBufferId = -1);

  void setBlendEquation(const gl::GLenum mode, const int drawBufferId = -1);
  void setBlendEquationSeparate(const gl::GLenum modeRGB,
                                const gl::GLenum modeAlpha,
                                const int drawBufferId = -1);

  void setStencilOp(const gl::GLenum sfail,
                    const gl::GLenum dpfail,
                    const gl::GLenum dppass);
  void setStencilOpSeparate(const gl::GLenum face,
                            const gl::GLenum sfail,
                            const gl::GLenum dpfail,
                            const gl::GLenum dppass);
  void setStencilFunc(const gl::GLenum func, const gl::GLint ref, const gl::GLuint mask);
  void setStencilFuncSeparate(const gl::GLenum face,
                              const gl::GLenum func,
                              const gl::GLint ref,
                              const gl::GLuint mask);
  void setStencilMask(const gl::GLuint mask);
  void setStencilMaskSeparate(const gl::GLenum face, const gl::GLuint mask);

  void setLineWidth(const float lineWidth);
  void setMinSampleShading(const float minSampleShading);

  void bindResource(const Resources::GLResourceShPtr& rsrc);
  void unbindAllTextureResources();
  void bindTexture2d(const Resources::GLTexture2dShPtr& texRsrc);
  void bindTexture2dArray(const Resources::GLTexture2dArrayShPtr& texArrayRsrc);
  void bindVertexBuffer(const Resources::GLVertexBufferShPtr& vboRsrc);
  void bindFramebuffer(
      const Resources::GLFramebufferShPtr& fboRsrc,
      const Resources::FboBind bindType = Resources::FboBind::READ_AND_DRAW);
  void bindShader(const Resources::GLShaderShPtr& shaderRsrc);
  void bindVertexArray(const Resources::GLVertexArrayShPtr& vaoRsrc);
  void bindRenderbuffer(const Resources::GLRenderbufferShPtr& rboRsrc);
  void bindReadPixelBuffer(const Resources::GLPixelBuffer2dShPtr& pboRsrc);
  void bindWritePixelBuffer(const Resources::GLPixelBuffer2dShPtr& pboRsrc);
  void bindUniformBuffer(const Resources::GLUniformBufferShPtr& uboRsrc);
  void bindIndexBuffer(const Resources::GLIndexBufferShPtr& uboRsrc);
  void bindIndirectDrawBuffer(const Resources::GLIndirectDrawBufferShPtr& indirectRsrc);
  void bindShaderStorageBuffer(const Resources::GLShaderStorageBufferShPtr& ssboRsrc);

  Resources::GLTexture2dShPtr getBoundTexture2d() const;
  bool hasBoundTexture2d() const;

  Resources::GLTexture2dArrayShPtr getBoundTexture2dArray() const;
  bool hasBoundTexture2dArray() const;

  Resources::GLVertexBufferShPtr getBoundVertexBuffer() const;
  bool hasBoundVertexBuffer() const;

  Resources::GLFramebufferShPtr getBoundFramebuffer(
      const Resources::FboBind bindType) const;
  bool hasBoundFramebuffer(const Resources::FboBind bindType) const;

  Resources::GLShaderShPtr getBoundShader() const;
  bool hasBoundShader() const;

  Resources::GLVertexArrayShPtr getBoundVertexArray() const;
  bool hasBoundVertexArray() const;

  Resources::GLRenderbufferShPtr getBoundRenderbuffer() const;
  bool hasBoundRenderbuffer() const;

  Resources::GLPixelBuffer2dShPtr getBoundReadPixelBuffer() const;
  bool hasBoundReadPixelBuffer() const;

  Resources::GLPixelBuffer2dShPtr getBoundWritePixelBuffer() const;
  bool hasBoundWritePixelBuffer() const;

  Resources::GLUniformBufferShPtr getBoundUniformBuffer() const;
  bool hasBoundUniformBuffer() const;

  Resources::GLIndexBufferShPtr getBoundIndexBuffer() const;
  bool hasBoundIndexBuffer() const;

  Resources::GLIndirectDrawBufferShPtr getBoundIndirectDrawBuffer() const;
  bool hasBoundIndirectDrawBuffer() const;

  Resources::GLIndirectDrawVertexBufferShPtr getBoundIndirectDrawVertexBuffer() const;
  bool hasBoundIndirectDrawVertexBuffer() const;

  Resources::GLIndirectDrawIndexBufferShPtr getBoundIndirectDrawIndexBuffer() const;
  bool hasBoundIndirectDrawIndexBuffer() const;

  Resources::GLShaderStorageBufferShPtr getBoundShaderStorageBuffer() const;
  bool hasBoundShaderStorageBuffer() const;

  void drawVertexBuffers(const gl::GLenum primitiveMode,
                         const size_t startIndex = 0,
                         int numItemsToDraw = -1,
                         const Resources::GLBufferLayoutShPtr& layoutPtr = nullptr);

  void drawIndirectVertexBuffers(const gl::GLenum primitiveMode,
                                 const size_t startIndex = 0,
                                 int numItemsToDraw = -1);

  void drawInstancedVertexBuffers(const gl::GLenum primitiveMode,
                                  const size_t startInstancedIndex = 0,
                                  int numItemsToDrawInstanced = -1,
                                  const int startInstancesIndex = 0,
                                  int numInstances = -1);

  void drawIndexBuffers(const gl::GLenum primitiveMode,
                        const size_t startIndex = 0,
                        int numItemsToDraw = -1);
  void drawIndirectIndexBuffers(const gl::GLenum primitiveMode,
                                const size_t startIndex = 0,
                                int numItemsToDraw = -1);

  void drawInstancedIndexBuffers(const gl::GLenum primitiveMode,
                                 const size_t startInstancedIndex = 0,
                                 int numItemsToDrawInstanced = -1,
                                 const size_t startInstancesIndex = 0,
                                 int numInstances = -1);

  void getReadFramebufferPixels(const gl::GLenum attachment,
                                const size_t startx,
                                const size_t starty,
                                const size_t width,
                                const size_t height,
                                const gl::GLenum format,
                                const gl::GLenum type,
                                gl::GLvoid* data);

  void getBoundTexture2dPixels(const size_t width,
                               const size_t height,
                               const gl::GLenum format,
                               const gl::GLenum type,
                               gl::GLvoid* data);

  // TODO(croot): get the pixels from a specific layer in a texture2d array?
  // Not sure how to do this without first getting all the data in the texture
  // array and then returning a subset of that data. This could be costly depending
  // on the size of the texture array.
  void getBoundTexture2dArrayPixels(const size_t width,
                                    const size_t height,
                                    const size_t depth,
                                    const gl::GLenum format,
                                    const gl::GLenum type,
                                    gl::GLvoid* data);

  static GLRenderer* getCurrentThreadRenderer();

  // force completion on current thread, for timing purposes
  void finish();

  // debugging
  void enableDebugging(gl::GLDEBUGPROC callback, void* userParam, bool synchronous);

  // profiling
  void enableProfiling();
  GLProfilerShPtr getProfiler();

 protected:
  GLRenderer(const RendererSettings& settings)
      : Renderer(settings), _glloaderInitialized(false), _bindState(this) {}

  virtual void _makeActiveOnCurrentThreadImpl() = 0;
  virtual void _makeInactiveImpl() = 0;

  void _initGLLoader();
  void _cleanupResources();

  GLResourceManagerShPtr _glRsrcMgrPtr;
  GLProfilerShPtr _glProfilerPtr;
  ShaderCompiler::LibraryShPtr _shaderLibraryPtr;

 private:
  template <typename T>
  struct TypeToGLGetSelector {};

  virtual void initializeGL() = 0;
  void _initExtensions();

  void setResourceManager(const GLResourceManagerShPtr& glRsrcMgr);
  void setShaderLibrary(ShaderCompiler::LibraryShPtr shaderLibrary);

  bool _glloaderInitialized;

  std::set<std::string> _supportedExtensions;
  State::GLBindState _bindState;

  static std::mutex _currRendererMtx;

  friend class GLWindow;
  friend class ::Rendering::RendererFactory;
};

// specializations
template <>
struct GLRenderer::TypeToGLGetSelector<bool> {
  using gltype = gl::GLboolean;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<int> {
  using gltype = int;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<float> {
  using gltype = float;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<double> {
  using gltype = double;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<int64_t> {
  using gltype = int64_t;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<gl::GLenum> {
  using gltype = gl::GLenum;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int, gltype*);
};

}  // namespace GL

}  // namespace Rendering

#endif  // RENDERING_GL_GLRENDERER_H_
