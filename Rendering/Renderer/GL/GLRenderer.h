#ifndef RENDERING_GL_GLRENDERER_H_
#define RENDERING_GL_GLRENDERER_H_

#include "Types.h"
#include "Resources/Types.h"
#include "../../Renderer.h"
#include "../../Objects/Types.h"
#include "State/GLBindState.h"
#include <GL/glew.h>
#include <cstdint>
#include <vector>
#include <mutex>

namespace Rendering {

namespace GL {

class GLRenderer : public Renderer {
 public:
  virtual ~GLRenderer();

  void initialize() final;
  void makeActiveOnCurrentThread(Window* window = nullptr) final;
  void makeInactive() final;
  bool isActiveOnCurrentThread(Window* window = nullptr) final;

  // TODO(croot): add a renderer type enum and get the renderer type?
  bool isGLRenderer() final { return true; }
  GLResourceManagerShPtr getResourceManager();

#ifdef GLEW_MX
  GLEWContext* glewGetContext();
  const GLEWContext* glewGetContext() const;
#endif

  const GLWindow* getPrimaryGLWindow() const;
  GLWindow* getPrimaryGLWindow();
  size_t getGpuId() const;

  const std::set<std::string>& getSupportedExtensions() const;
  bool supportsExtension(const std::string& extStr) const;

  /** State related functions **/

  // TODO(croot): Eventually put in a state machine class
  // that could handle push/pop of state for passes
  // in addition to querying, but for now, just to get things
  // up and running, just do a fixed-function state lookup
  template <typename T>
  T getAttr(const GLenum attrName) {
    typename TypeToGLGetSelector<T>::gltype rtn;
    TypeToGLGetSelector<T>::getFunc(attrName, &rtn);
    return rtn;
  }

  template <typename T, int numElems = 1>
  std::array<T, numElems> getAttrv(const GLenum attrName) {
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

  void setDepthFunc(const GLenum func);

  void setViewport(const int x, const int y, const int width, const int height);
  void setViewport(const Objects::Viewport& viewport);
  Objects::Viewport getViewport() const;

  void enable(const GLenum attr);
  void disable(const GLenum attr);
  void setEnabled(const GLenum attr, const bool enabled);

  void setBlendColor(const Colors::ColorRGBA& color);
  void setBlendColor(const std::array<float, 4>& color);
  void setBlendColor(const float r, const float g, const float b, const float a);
  void setBlendFunc(const GLenum srcFactor, const GLenum dstFactor, const int drawBufferId = -1);
  void setBlendFuncSeparate(const GLenum srcRGB,
                            const GLenum dstRGB,
                            const GLenum srcAlpha,
                            const GLenum dstAlpha,
                            const int drawBufferId = -1);

  void setBlendEquation(const GLenum mode, const int drawBufferId = -1);
  void setBlendEquationSeparate(const GLenum modeRGB, const GLenum modeAlpha, const int drawBufferId = -1);

  void setLineWidth(const float lineWidth);
  void setMinSampleShading(const float minSampleShading);

  void bindResource(const Resources::GLResourceShPtr& rsrc);
  void bindTexture2d(const Resources::GLTexture2dShPtr& texRsrc);
  void bindTexture2dArray(const Resources::GLTexture2dArrayShPtr& texArrayRsrc);
  void bindVertexBuffer(const Resources::GLVertexBufferShPtr& vboRsrc);
  void bindFramebuffer(const Resources::GLFramebufferShPtr& fboRsrc,
                       const Resources::FboBind bindType = Resources::FboBind::READ_AND_DRAW);
  void bindShader(const Resources::GLShaderShPtr& shaderRsrc);
  void bindVertexArray(const Resources::GLVertexArrayShPtr& vaoRsrc);
  void bindRenderbuffer(const Resources::GLRenderbufferShPtr& rboRsrc);
  void bindReadPixelBuffer(const Resources::GLPixelBuffer2dShPtr& pboRsrc);
  void bindWritePixelBuffer(const Resources::GLPixelBuffer2dShPtr& pboRsrc);
  void bindUniformBuffer(const Resources::GLUniformBufferShPtr& uboRsrc);
  void bindIndexBuffer(const Resources::GLIndexBufferShPtr& uboRsrc);
  void bindIndirectDrawBuffer(const Resources::GLIndirectDrawBufferShPtr& indirectRsrc);

  Resources::GLTexture2dShPtr getBoundTexture2d() const;
  bool hasBoundTexture2d() const;

  Resources::GLTexture2dArrayShPtr getBoundTexture2dArray() const;
  bool hasBoundTexture2dArray() const;

  Resources::GLVertexBufferShPtr getBoundVertexBuffer() const;
  bool hasBoundVertexBuffer() const;

  Resources::GLFramebufferShPtr getBoundFramebuffer(const Resources::FboBind bindType) const;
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

  void drawVertexBuffers(const GLenum primitiveMode,
                         const size_t startIndex = 0,
                         int numItemsToDraw = -1,
                         const Resources::GLBufferLayoutShPtr& layoutPtr = nullptr);

  void drawIndirectVertexBuffers(const GLenum primitiveMode, const size_t startIndex = 0, int numItemsToDraw = -1);

  void drawInstancedVertexBuffers(const GLenum primitiveMode,
                                  const size_t startInstancedIndex = 0,
                                  int numItemsToDrawInstanced = -1,
                                  const int startInstancesIndex = 0,
                                  int numInstances = -1);

  void drawIndexBuffers(const GLenum primitiveMode, const size_t startIndex = 0, int numItemsToDraw = -1);
  void drawIndirectIndexBuffers(const GLenum primitiveMode, const size_t startIndex = 0, int numItemsToDraw = -1);

  void drawInstancedIndexBuffers(const GLenum primitiveMode,
                                 const size_t startInstancedIndex = 0,
                                 int numItemsToDrawInstanced = -1,
                                 const size_t startInstancesIndex = 0,
                                 int numInstances = -1);

  void getReadFramebufferPixels(const GLenum attachment,
                                const size_t startx,
                                const size_t starty,
                                const size_t width,
                                const size_t height,
                                const GLenum format,
                                const GLenum type,
                                GLvoid* data);

  void getBoundTexture2dPixels(const size_t width,
                               const size_t height,
                               const GLenum format,
                               const GLenum type,
                               GLvoid* data);

  // TODO(croot): get the pixels from a specific layer in a texture2d array?
  // Not sure how to do this without first getting all the data in the texture
  // array and then returning a subset of that data. This could be costly depending
  // on the size of the texture array.
  void getBoundTexture2dArrayPixels(const size_t width,
                                    const size_t height,
                                    const size_t depth,
                                    const GLenum format,
                                    const GLenum type,
                                    GLvoid* data);

  static GLRenderer* getCurrentThreadRenderer();
  static Window* getCurrentThreadWindow();
  // static void setInactiveRendererCurrentOnThread();

 protected:
  // GLRenderer(const WindowShPtr& parentWindowPtr);
  GLRenderer(const RendererSettings& settings);

  virtual void _makeActiveOnCurrentThreadImpl(Window* window) = 0;
  virtual void _makeInactiveImpl() = 0;

  void _initGLEW(GLWindow* primaryWindow = nullptr);
  void _cleanupResources();

  GLResourceManagerShPtr _glRsrcMgrPtr;

 private:
  template <typename T>
  struct TypeToGLGetSelector {};

  virtual void initializeGL() = 0;
  void _initExtensions();

  void setResourceManager(const GLResourceManagerShPtr& glRsrcMgr);

  bool _glewInitialized;

#ifdef GLEW_MX
  /** Needed for multiple rendering contexts using GLEW. **/
  // TODO(croot): in http://glew.sourceforge.net/advanced.html
  // where it discusses GLEW MX, item #4 says:
  //
  // "Make sure that you call glewInit() after creating the GLEWContext object "
  // "in each rendering context. Note, that the GLEWContext pointer returned by "
  // "glewGetContext() has to reside in global or thread-local memory."
  //
  // I'm not sure if creating the context here as part of a GLRenderer class
  // satisfies this point.. However, pointers to GLRenderer instances can be put
  // in thread local memory.
  GLEWContext _glewContext;
#endif

  std::set<std::string> _supportedExtensions;
  State::GLBindState _bindState;

  static std::mutex _currRendererMtx;

  friend class GLWindow;
  friend class ::Rendering::WindowManager;
};

// specializations
template <>
struct GLRenderer::TypeToGLGetSelector<bool> {
  using gltype = GLboolean;
  static void getFunc(const GLenum, gltype*);
  static void getIndexedFunc(const GLenum, const int, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<int> {
  using gltype = int;
  static void getFunc(const GLenum, gltype*);
  static void getIndexedFunc(const GLenum, const int, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<float> {
  using gltype = float;
  static void getFunc(const GLenum, gltype*);
  static void getIndexedFunc(const GLenum, const int, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<double> {
  using gltype = double;
  static void getFunc(const GLenum, gltype*);
  static void getIndexedFunc(const GLenum, const int, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<int64_t> {
  using gltype = int64_t;
  static void getFunc(const GLenum, gltype*);
  static void getIndexedFunc(const GLenum, const int, gltype*);
};

}  // namespace GL

}  // namespace Rendering

#endif  // RENDERING_GL_GLRENDERER_H_
