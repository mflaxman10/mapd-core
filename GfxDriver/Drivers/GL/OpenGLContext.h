#ifndef GFXDRIVER_GL_OPENGL_CONTEXT_H_
#define GFXDRIVER_GL_OPENGL_CONTEXT_H_

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include "../../DeviceContext.h"
#include "../../Objects/Viewport.h"

#include "GLResourceManager.h"
#include "Resources/Types.h"
#include "State/GLBindState.h"
#include "Types.h"

#include <mutex>
#include <vector>

namespace GfxDriver {

namespace GL {

class OpenGLContext : public DeviceContext {
 public:
  OpenGLContext(const BaseDriver& driver, const RendererSettings& settings);
  ~OpenGLContext() override;

  // TODO(scb) - this function will strip away the constness and perform the
  // required down cast to get an OpenGLContext pointer that can be used in QRM.
  // This is TEMPORARY while work on finishing up the abstraction of the GfxDriver
  // layer. It serves as an easy function to search for to locate all the places
  // where we need to do this conversion, instead of having the casting scattered around
  static OpenGLContext* getGLFromDevice(const DeviceContext& deviceContext);

  // GLDeviceContext
  //
  GLResourceManager& getResourceManager() const;

  // Capabilities

  // State related functions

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

  // TODO(scb): Most of the following functions are either setting rasterizer state
  // or leading to functions that should be in a command list. Break this up into
  // a rasterizer state class for the fixed function raster bits (viewport, blending),
  // and command submission (draw calls, binding, etc).

  void setClearColor(const ColorRGBA& color) const final;
  void setClearColor(const std::array<float, 4>& color) const final;
  void setClearColor(const float r,
                     const float g,
                     const float b,
                     const float a) const final;
  void setClearDepth(const float depth) const final;

  void clearColorAttachment(const ColorRGBA& color, int32_t drawBufferId = 0);
  void clearColorAttachment(const std::array<int32_t, 4>& values,
                            int32_t drawBufferId = 0);
  void clearColorAttachment(const std::array<uint32_t, 4>& values,
                            int32_t drawBufferId = 0);
  void clearColorAttachment(const std::array<float, 4>& values, int32_t drawBufferId = 0);
  void clearDepthAttachment(const float depth);
  void clearStencilAttachment(const int32_t stencil);
  void clearDepthAndStencil(const float depth, const int32_t stencil);

  void clearColor() const final;
  void clearDepth() const final;
  void clearAll() const final;

  void setColorMask(const bool writeRed,
                    const bool writeGreen,
                    const bool writeBlue,
                    const bool writeAlpha,
                    const int32_t drawBufferId = -1);
  void setDepthMask(const bool writeDepth);

  void setDepthFunc(const gl::GLenum func);

  void setViewport(const uint32_t x,
                   const uint32_t y,
                   const uint32_t width,
                   const uint32_t height);
  void setViewport(const Objects::Viewport& viewport);
  Objects::Viewport getViewport() const;

  void enable(const gl::GLenum attr);
  void disable(const gl::GLenum attr);
  void setEnabled(const gl::GLenum attr, const bool enabled);

  void setBlendColor(const ColorRGBA& color);
  void setBlendColor(const std::array<float, 4>& color);
  void setBlendColor(const float r, const float g, const float b, const float a);
  void setBlendFunc(const gl::GLenum srcFactor,
                    const gl::GLenum dstFactor,
                    const int32_t drawBufferId = -1);
  void setBlendFuncSeparate(const gl::GLenum srcRGB,
                            const gl::GLenum dstRGB,
                            const gl::GLenum srcAlpha,
                            const gl::GLenum dstAlpha,
                            const int32_t drawBufferId = -1);

  void setBlendEquation(const gl::GLenum mode, const int32_t drawBufferId = -1);
  void setBlendEquationSeparate(const gl::GLenum modeRGB,
                                const gl::GLenum modeAlpha,
                                const int32_t drawBufferId = -1);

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

  void bindResource(const GLResourceShPtr& rsrc);
  void unbindAllTextureResources();
  void bindTexture2d(const GLTexture2d* texRsrc);
  void bindTexture2dArray(const GLTexture2dArray* texArrayRsrc);
  void bindVertexBuffer(const GLVertexBufferShPtr& vboRsrc);
  void bindFramebuffer(const GLFramebufferShPtr& fboRsrc,
                       const FboBind bindType = FboBind::READ_AND_DRAW);
  void bindShader(const GLShaderShPtr& shaderRsrc);
  void bindVertexArray(const GLVertexArrayShPtr& vaoRsrc);
  void bindReadPixelBuffer(const GLPixelBuffer2dShPtr& pboRsrc);
  void bindWritePixelBuffer(const GLPixelBuffer2dShPtr& pboRsrc);
  void bindUniformBuffer(const GLUniformBufferShPtr& uboRsrc);
  void bindIndexBuffer(const GLIndexBufferShPtr& uboRsrc);
  void bindIndirectDrawBuffer(const GLIndirectDrawBufferShPtr& indirectRsrc);
  void bindShaderStorageBuffer(const GLShaderStorageBufferShPtr& ssboRsrc);

  const GLTexture2d* getBoundTexture2d() const;
  bool hasBoundTexture2d() const;

  const GLTexture2dArray* getBoundTexture2dArray() const;
  bool hasBoundTexture2dArray() const;

  GLVertexBufferShPtr getBoundVertexBuffer() const;
  bool hasBoundVertexBuffer() const;

  GLFramebufferShPtr getBoundFramebuffer(const FboBind bindType) const;
  bool hasBoundFramebuffer(const FboBind bindType) const;

  GLShaderShPtr getBoundShader() const;
  bool hasBoundShader() const;

  GLVertexArrayShPtr getBoundVertexArray() const;
  bool hasBoundVertexArray() const;

  GLPixelBuffer2dShPtr getBoundReadPixelBuffer() const;
  bool hasBoundReadPixelBuffer() const;

  GLPixelBuffer2dShPtr getBoundWritePixelBuffer() const;
  bool hasBoundWritePixelBuffer() const;

  GLUniformBufferShPtr getBoundUniformBuffer() const;
  bool hasBoundUniformBuffer() const;

  GLIndexBufferShPtr getBoundIndexBuffer() const;
  bool hasBoundIndexBuffer() const;

  GLIndirectDrawBufferShPtr getBoundIndirectDrawBuffer() const;
  bool hasBoundIndirectDrawBuffer() const;

  GLIndirectDrawVertexBufferShPtr getBoundIndirectDrawVertexBuffer() const;
  bool hasBoundIndirectDrawVertexBuffer() const;

  GLIndirectDrawIndexBufferShPtr getBoundIndirectDrawIndexBuffer() const;
  bool hasBoundIndirectDrawIndexBuffer() const;

  GLShaderStorageBufferShPtr getBoundShaderStorageBuffer() const;
  bool hasBoundShaderStorageBuffer() const;

  void drawVertexBuffers(const gl::GLenum primitiveMode,
                         const uint32_t startIndex = 0,
                         int32_t numItemsToDraw = -1,
                         const GLBufferLayoutShPtr& layoutPtr = nullptr);

  void drawIndirectVertexBuffers(const gl::GLenum primitiveMode,
                                 const uint32_t startIndex = 0,
                                 int32_t numItemsToDraw = -1);

  void drawInstancedVertexBuffers(const gl::GLenum primitiveMode,
                                  const uint32_t startInstancedIndex = 0,
                                  int32_t numItemsToDrawInstanced = -1,
                                  const uint32_t startInstancesIndex = 0,
                                  int32_t numInstances = -1);

  void drawIndexBuffers(const gl::GLenum primitiveMode,
                        const uint32_t startIndex = 0,
                        int32_t numItemsToDraw = -1);
  void drawIndirectIndexBuffers(const gl::GLenum primitiveMode,
                                const uint32_t startIndex = 0,
                                int32_t numItemsToDraw = -1);

  void drawInstancedIndexBuffers(const gl::GLenum primitiveMode,
                                 const uint32_t startInstancedIndex = 0,
                                 int32_t numItemsToDrawInstanced = -1,
                                 const uint32_t startInstancesIndex = 0,
                                 int32_t numInstances = -1);

  void drawFullscreenQuad();

  void getReadFramebufferPixels(const gl::GLenum attachment,
                                const uint32_t startx,
                                const uint32_t starty,
                                const uint32_t width,
                                const uint32_t height,
                                const gl::GLenum format,
                                const gl::GLenum type,
                                gl::GLvoid* data);

  // TODO(scb) possibly move this directly into GLTexture2d. It is currently
  // only used by accumulation to read back the extents texture. In Vulkan
  // it will need to come through a staging buffer, and will also need to be
  // properly fenced, so maybe just wait until we formalize that API.
  void getTexture2dPixels(const GLTexture2d* texturePtr,
                          const uint32_t width,
                          const uint32_t height,
                          const gl::GLenum format,
                          const gl::GLenum type,
                          gl::GLsizei numBytes,
                          gl::GLvoid* data);

  // flush pending command buffers to make sure they're on the gpu
  void flush();

  // force completion on current thread, for timing purposes
  void finish();

  // debugging
  void enableDebugging(gl::GLDEBUGPROC callback, void* userParam, bool synchronous);

  // profiling
  void enableProfiling();
  GLProfilerShPtr getProfiler();

 protected:
  void _cleanupResources();

  GLResourceManagerUqPtr _glRsrcMgrPtr;
  GLProfilerShPtr _glProfilerPtr;

 private:
  template <typename T>
  struct TypeToGLGetSelector {};

  void _createResourceManager(const ShaderManager& shaderMgr) final;

  GLBindState _bindState;

  // empty VAO to use for full-screen quads
  // manage as a raw GL object because we are
  // going to remove the GLVertexArray class
  gl::GLuint _emptyVAO = 0;
};

// specializations
template <>
struct OpenGLContext::TypeToGLGetSelector<bool> {
  using gltype = gl::GLboolean;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

template <>
struct OpenGLContext::TypeToGLGetSelector<int32_t> {
  using gltype = int32_t;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

template <>
struct OpenGLContext::TypeToGLGetSelector<float> {
  using gltype = float;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

template <>
struct OpenGLContext::TypeToGLGetSelector<double> {
  using gltype = double;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

template <>
struct OpenGLContext::TypeToGLGetSelector<int64_t> {
  using gltype = int64_t;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

template <>
struct OpenGLContext::TypeToGLGetSelector<gl::GLenum> {
  using gltype = gl::GLenum;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

}  // namespace GL

}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_GLDEVICE_CONTEXT_H_
