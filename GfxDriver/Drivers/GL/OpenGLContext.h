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
  OpenGLContext(const BaseDriver& driver, DeviceId gpu_id);
  ~OpenGLContext() override;

  // TODO(scb) - this function will strip away the constness and perform the
  // required down cast to get an OpenGLContext pointer that can be used in QRM.
  // This is TEMPORARY while work on finishing up the abstraction of the GfxDriver
  // layer. It serves as an easy function to search for to locate all the places
  // where we need to do this conversion, instead of having the casting scattered around
  static OpenGLContext* getGLFromDevice(const DeviceContext& device_context);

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
  void setClearColor(const std::array<float, 4>& color) const final;
  void setClearColor(const float r,
                     const float g,
                     const float b,
                     const float a) const final;
  void setClearDepth(const float depth) const final;

  void clearStencilAttachment(const int32_t stencil);

  void clearColor() const final;
  void clearDepth() const final;
  void clearAll() const final;

  void setColorMask(const bool write_red,
                    const bool write_green,
                    const bool write_blue,
                    const bool write_alpha,
                    const int32_t draw_buffer_id = -1);
  void setDepthMask(const bool write_depth);

  void setDepthFunc(const gl::GLenum func);

  void setViewport(const uint32_t x,
                   const uint32_t y,
                   const uint32_t width,
                   const uint32_t height);
  void setViewport(const Objects::Viewport& viewport);
  Objects::Viewport getViewport() const final;

  void enable(const gl::GLenum attr);
  void disable(const gl::GLenum attr);
  void setEnabled(const gl::GLenum attr, const bool enabled);

  void setBlendColor(const ColorRGBA& color);
  void setBlendColor(const std::array<float, 4>& color);
  void setBlendColor(const float r, const float g, const float b, const float a);
  void setBlendFunc(const gl::GLenum src_factor,
                    const gl::GLenum dst_factor,
                    const int32_t draw_buffer_id = -1);
  void setBlendFuncSeparate(const gl::GLenum src_rgb,
                            const gl::GLenum dst_rgb,
                            const gl::GLenum src_alpha,
                            const gl::GLenum dst_alpha,
                            const int32_t draw_buffer_id = -1);

  void setBlendEquation(const gl::GLenum mode, const int32_t draw_buffer_id = -1);
  void setBlendEquationSeparate(const gl::GLenum mode_rgb,
                                const gl::GLenum mode_alpha,
                                const int32_t draw_buffer_id = -1);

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

  void unbindAllTextureResources();
  void bindTexture2d(const Texture2d* texture);
  void bindTexture2dArray(const Texture2dArray* texture_array);
  void bindVertexBuffer(const Buffer* vbo);
  void bindFramebuffer(const Framebuffer* fbo);
  void bindShader(const Shader* shader);  // DEPRECATE!
  void bindVertexArray(const GLVertexArray* vao);
  void bindReadPixelBuffer(const Buffer* pbo);
  void bindWritePixelBuffer(const Buffer* pbo);
  void bindUniformBuffer(const Buffer* ubo);
  void bindIndexBuffer(const Buffer* ubo);
  void bindIndirectDrawBuffer(const Buffer* indirect);
  void bindShaderStorageBuffer(const Buffer* ssbo);

  void bindMaterial(const MaterialUqPtr& shader);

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

  void drawVertexBuffers(const gl::GLenum primitive_mode,
                         const uint32_t start_index = 0,
                         int32_t num_items_to_draw = -1,
                         const GLBufferLayoutShPtr& layout = nullptr);

  void drawIndirectVertexBuffers(const gl::GLenum primitive_mode,
                                 const uint32_t start_index = 0,
                                 int32_t num_items_to_draw = -1);

  void drawInstancedVertexBuffers(const gl::GLenum primitive_mode,
                                  const uint32_t start_instanced_index = 0,
                                  int32_t num_items_to_draw_instanced = -1,
                                  const uint32_t start_instances_index = 0,
                                  int32_t num_instances = -1);

  void drawIndirectIndexBuffers(const gl::GLenum primitive_mode,
                                const uint32_t start_index = 0,
                                int32_t num_items_to_draw = -1);

  void drawInstancedIndexBuffers(const gl::GLenum primitive_mode,
                                 const uint32_t start_instanced_index = 0,
                                 int32_t num_items_to_draw_instanced = -1,
                                 const uint32_t start_instances_index = 0,
                                 int32_t num_instances = -1);

  void drawFullscreenQuad();

  // flush pending command buffers to make sure they're on the gpu
  void flush();

  // force completion on current thread, for timing purposes
  void finish();

  // profiling
  void enableProfiling();
  GLProfilerShPtr getProfiler();

 protected:
  void cleanupResources();

  GLResourceManagerUqPtr gl_resource_mgr_;
  GLProfilerShPtr gl_profiler_;

 private:
  template <typename T>
  struct TypeToGLGetSelector {};

  void createResourceManager(const ShaderManager& shader_mgr) final;

  GLBindState bind_state_;

  // empty VAO to use for full-screen quads
  gl::GLuint empty_vao_ = 0;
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
