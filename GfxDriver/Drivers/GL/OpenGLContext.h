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
#include "GfxDriver/Pipeline/Types.h"
#include "GfxDriver/Resources/RenderPass.h"

namespace gfx {

namespace GL {

class OpenGLContext : public DeviceContext {
 public:
  OpenGLContext(const BaseDriver& driver);
  ~OpenGLContext() override;

  // TODO(scb) - this function will strip away the constness and perform the
  // required down cast to get an OpenGLContext pointer that can be used in QRM.
  // This is TEMPORARY while work on finishing up the abstraction of the GfxDriver
  // layer. It serves as an easy function to search for to locate all the places
  // where we need to do this conversion, instead of having the casting scattered around
  static OpenGLContext* getGLFromDevice(const DeviceContext& device_context);

  // Initialize constant OpenGLContext state (clip control, clear values, etc.)
  void init();

  // DeviceContext
  //
  ResourceManager& getResourceManager() const override;
  DeviceCapabilityBits getCapabilityBits() const final;
  void resetCommandPools() const final {}

  void clearAttachmentsToZero(RenderPass::ClearBits clear_bits) const;

  // pipelines
  void bindPipeline(const Pipeline& pipeline);
  void comparePipeline(const Pipeline& pipeline);
  void unbindPipeline();

  void setViewport(const uint32_t x,
                   const uint32_t y,
                   const uint32_t width,
                   const uint32_t height);

  void bindFramebuffer(const Framebuffer* fbo);
  void bindVertexArray(const GLVertexArray* vao);
  void bindWritePixelBuffer(const GLPixelBuffer2d* pbo);
  void bindIndirectDrawVertexBuffer(const IndirectDrawVertexBuffer* indirect);
  void bindIndirectDrawIndexBuffer(const IndirectDrawIndexBuffer* indirect);
  void bindUniformBuffer(const uint32_t binding, const UniformBuffer* ubo);
  void bindShaderStorageBuffer(const uint32_t binding, const LayoutBuffer* ssbo);

  void bindMaterial(const Material* material);

  const Framebuffer* getBoundFramebuffer() const;
  const GLVertexArray* getBoundVertexArray() const;
  const GLPixelBuffer2d* getBoundWritePixelBuffer() const;
  const IndirectDrawVertexBuffer* getBoundIndirectDrawVertexBuffer() const;
  const IndirectDrawIndexBuffer* getBoundIndirectDrawIndexBuffer() const;

  void drawVertexBuffers(const gl::GLenum primitive_mode,
                         const uint32_t start_index = 0,
                         int32_t num_items_to_draw = -1,
                         const BufferLayoutShPtr& layout = nullptr);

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

  void drawMeshTasksNV(const uint32_t task_count, const uint32_t first_task);

  void drawFullscreenQuad();

  void fillBuffer(const Buffer& buffer,
                  uint32_t data,
                  uint64_t num_bytes,
                  uint64_t offset);

  void copyBuffer(const Buffer& src_buffer,
                  const Buffer& dst_buffer,
                  uint64_t num_bytes,
                  uint64_t src_offset,
                  uint64_t dst_offset);

  void memoryBarrier(ImageMemoryBarrierType barrier_type);

  void dispatchCompute(const uint32_t group_count_x,
                       const uint32_t group_count_y,
                       const uint32_t group_count_z);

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
  void createCommandList() final;

  DeviceCapabilityBits capability_bits_;
  GLBindState bind_state_;
  const Material* current_material_;

  // empty VAO to use for full-screen quads
  gl::GLuint empty_vao_ = 0;
};

}  // namespace GL

}  // namespace gfx
