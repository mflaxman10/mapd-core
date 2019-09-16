#pragma once

#include <mutex>
#include <vector>

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Drivers/GL/GLResourceManager.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/State/GLBindState.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Objects/Viewport.h"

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

  // DeviceContext
  //
  ResourceManager& getResourceManager() const override;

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

  void unbindAllTextureResources();
  void bindTexture2d(const Texture2d* texRsrc);
  void bindTexture2dArray(const Texture2dArray* texArrayRsrc);
  void bindVertexBuffer(const Buffer* vboRsrc);
  void bindFramebuffer(const Framebuffer* fboRsrc);
  void bindShader(const Shader* shaderRsrc);  // DEPRECATE!
  void bindVertexArray(const GLVertexArray* vaoRsrc);
  void bindReadPixelBuffer(const Buffer* pboRsrc);
  void bindWritePixelBuffer(const Buffer* pboRsrc);
  void bindUniformBuffer(const Buffer* uboRsrc);
  void bindIndexBuffer(const Buffer* uboRsrc);
  void bindIndirectDrawBuffer(const Buffer* indirectRsrc);
  void bindShaderStorageBuffer(const Buffer* ssboRsrc);

  void bindMaterial(const MaterialUqPtr& shaderRsrc);

  const Texture2d* getBoundTexture2d() const;
  bool hasBoundTexture2d() const;

  const Texture2dArray* getBoundTexture2dArray() const;
  bool hasBoundTexture2dArray() const;

  const Buffer* getBoundVertexBuffer() const;
  bool hasBoundVertexBuffer() const;

  const Framebuffer* getBoundFramebuffer() const;
  bool hasBoundFramebuffer() const;

  const Shader* getBoundShader() const;
  bool hasBoundShader() const;

  const GLVertexArray* getBoundVertexArray() const;
  bool hasBoundVertexArray() const;

  const Buffer* getBoundReadPixelBuffer() const;
  bool hasBoundReadPixelBuffer() const;

  const Buffer* getBoundWritePixelBuffer() const;
  bool hasBoundWritePixelBuffer() const;

  const Buffer* getBoundUniformBuffer() const;
  bool hasBoundUniformBuffer() const;

  const Buffer* getBoundIndexBuffer() const;
  bool hasBoundIndexBuffer() const;

  const Buffer* getBoundIndirectDrawBuffer() const;
  bool hasBoundIndirectDrawBuffer() const;

  const Buffer* getBoundIndirectDrawVertexBuffer() const;
  bool hasBoundIndirectDrawVertexBuffer() const;

  const Buffer* getBoundIndirectDrawIndexBuffer() const;
  bool hasBoundIndirectDrawIndexBuffer() const;

  const Buffer* getBoundShaderStorageBuffer() const;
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
