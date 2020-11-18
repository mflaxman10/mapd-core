#include "GfxDriver/Drivers/GL/GLResourceManager.h"

#include <exception>

#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLPrimitiveAssembly.h"
#include "GfxDriver/Drivers/GL/Resources/GLBaseBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLHostVisibleBufferWrapper.h"
#include "GfxDriver/Drivers/GL/Resources/GLPipeline.h"
#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"
#include "GfxDriver/Drivers/GL/Resources/GLRenderPass.h"

#define DEBUG_BOUND_DESTRUCTIONS 0

#if STORE_STACK_TRACE
#include <Shared/StackTrace.h>
#endif

namespace gfx {
namespace GL {

GLResourceManager::GLResourceManager(const DeviceContext& device_ctx,
                                     const ShaderManager& shader_mgr)
    : ResourceManager(device_ctx, shader_mgr) {}

GLResourceManager::~GLResourceManager() {
  cleanupResources();
}

resource_ptr<GLShaderProgram> GLResourceManager::createShaderProgram(
    std::string_view resource_tracking_string,
    ShaderCacheShPtrVector& caches) {
  auto r(std::make_unique<GLShaderProgram>(device_ctx_));
  r->initResource(resource_tracking_string, caches);
  return make_resource_ptr<GLShaderProgram>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<GLShaderProgram> GLResourceManager::cloneShaderProgramFrom(
    const GLShaderProgram* src_shader_program) {
  auto r(std::make_unique<GLShaderProgram>(device_ctx_));
  auto src_gl_shader_program = static_cast<const GLShaderProgram*>(src_shader_program);
  src_gl_shader_program->cloneTo(*r);
  auto resource_tracking_string = r->getTrackingData().origin;
  return make_resource_ptr<GLShaderProgram>(
      addResource(std::move(r), resource_tracking_string));
}

void GLResourceManager::destroyShaderProgram(
    resource_ptr<GLShaderProgram> shader_program) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(shader_program), ResourceType::kShaderProgram);
}

resource_ptr<Texture2d> GLResourceManager::createTexture2d(
    std::string_view resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format,
    uint32_t num_samples,
    ImageUsageBits usage_bits,
    TextureSamplerState sampler_state,
    const void* pixel_data) {
  auto r(std::make_unique<GLTexture2d>(device_ctx_,
                                       width,
                                       height,
                                       pixel_format,
                                       num_samples,
                                       std::move(sampler_state),
                                       pixel_data));
  return make_resource_ptr<Texture2d>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<Texture2dArray> GLResourceManager::createTexture2dArray(
    std::string_view resource_tracking_string,
    uint32_t width,
    uint32_t height,
    uint32_t depth,
    PixelFormat pixel_format,
    uint32_t num_samples,
    ImageUsageBits usage_bits,
    TextureSamplerState sampler_state) {
  auto r(std::make_unique<GLTexture2dArray>(device_ctx_,
                                            width,
                                            height,
                                            depth,
                                            pixel_format,
                                            num_samples,
                                            std::move(sampler_state)));
  return make_resource_ptr<Texture2dArray>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<RenderPass> GLResourceManager::createRenderPass(
    std::string_view resource_tracking_string,
    AttachmentManager& attachment_mgr,
    bool do_clear_attachments,
    ImageLayout initial_layout,
    ImageLayout final_layout,
    const std::vector<SubpassDescriptor>& subpass_descriptors) {
  auto r(
      std::make_unique<GLRenderPass>(device_ctx_, attachment_mgr, subpass_descriptors));
  return make_resource_ptr<RenderPass>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<Framebuffer> GLResourceManager::createFramebuffer(
    std::string_view resource_tracking_string,
    const RenderPass& render_pass,
    AttachmentManager& attachment_mgr,
    uint32_t width,
    uint32_t height,
    uint32_t num_samples) {
  auto r(std::make_unique<GLFramebuffer>(
      device_ctx_, render_pass, attachment_mgr, width, height, num_samples));
  return make_resource_ptr<Framebuffer>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<GLVertexArray> GLResourceManager::createVertexArray(
    std::string_view resource_tracking_string,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    const IndexBuffer* ibo) {
  auto r(std::make_unique<GLVertexArray>(
      device_ctx_, material, vbo_layout_attr_to_shader_attr_map, ibo));
  return make_resource_ptr<GLVertexArray>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<GLVertexArray> GLResourceManager::createInstancingVertexArray(
    std::string_view resource_tracking_string,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
    const VboLayoutAttrToShaderAttrMap& instances_attr_map,
    const uint32_t num_instances_per_attr,
    const IndexBuffer* instanced_ibo) {
  auto r(std::make_unique<GLVertexArray>(device_ctx_,
                                         material,
                                         instanced_attr_map,
                                         instances_attr_map,
                                         num_instances_per_attr,
                                         instanced_ibo));
  return make_resource_ptr<GLVertexArray>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<BufferWrapper> GLResourceManager::createPixelBuffer(
    std::string_view resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 {BufferType::kPixelBuffer,
                                  0,
                                  BufferUsageBits::kTransferDestBit,
                                  BufferAccessType::kHostVisible,
                                  BufferAccessFreq::kDynamic});
  auto buffer_wrapper = make_resource_ptr<BufferWrapper, GL::GLPixelBuffer2d>(
      std::move(buffer), width, height, pixel_format, nullptr);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> GLResourceManager::createPixelBuffer(
    std::string_view resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format,
    void* pixel_data) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 {BufferType::kPixelBuffer,
                                  0,
                                  BufferUsageBits::kTransferDestBit,
                                  BufferAccessType::kHostVisible,
                                  BufferAccessFreq::kDynamic});
  auto buffer_wrapper = make_resource_ptr<BufferWrapper, GL::GLPixelBuffer2d>(
      std::move(buffer), width, height, pixel_format, pixel_data);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

void GLResourceManager::destroyFramebuffer(resource_ptr<Framebuffer> framebuffer) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundFramebuffer() ==
      framebuffer.get()) {
    LOG_IF(WARNING, DEBUG_BOUND_DESTRUCTIONS)
        << "Destroying currently-bound Framebuffer '"
        << framebuffer->getTrackingData().origin << "'";
    OpenGLContext::getGLFromDevice(device_ctx_)->bindFramebuffer(nullptr);
  }
  removeResource(unlockResourcePtr(framebuffer), ResourceType::kFramebuffer);
}

void GLResourceManager::destroyVertexArray(resource_ptr<GLVertexArray> vao) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundVertexArray() == vao.get()) {
    LOG_IF(WARNING, DEBUG_BOUND_DESTRUCTIONS)
        << "Destroying currently-bound VAO '" << vao->getTrackingData().origin << "'";
    OpenGLContext::getGLFromDevice(device_ctx_)->bindVertexArray(nullptr);
  }
  removeResource(unlockResourcePtr(vao), ResourceType::kVertexArray);
}

resource_ptr<Buffer> GLResourceManager::createBaseBuffer(
    std::string_view resource_tracking_string,
    const BufferCreateInfo& create_info) {
  auto r = std::make_unique<GLBaseBuffer>(device_ctx_, create_info);
  return make_resource_ptr<Buffer>(addResource(std::move(r), resource_tracking_string));
}

resource_ptr<HostVisibleBufferWrapper> GLResourceManager::convertToHostVisibleBufferImpl(
    resource_ptr<BufferWrapper> source_buffer) {
  return make_resource_ptr<HostVisibleBufferWrapper, GLHostVisibleBufferWrapper>(
      std::move(source_buffer));
};

resource_ptr<Pipeline> GLResourceManager::createPipeline(
    std::string_view resource_tracking_string,
    const PipelineDescriptor* pipeline_descriptor,
    const Material* material,
    const PrimitiveAssembly* primitive_assembly) {
  auto r(std::make_unique<GLPipeline>(
      device_ctx_, pipeline_descriptor, material, primitive_assembly));
  return make_resource_ptr<Pipeline>(addResource(std::move(r), resource_tracking_string));
}

PrimitiveAssemblyUqPtr GLResourceManager::createPrimitiveAssembly(
    std::string_view resource_tracking_string,
    const PrimitiveTopology topology,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    const IndexBuffer* ibo) const {
  return std::make_unique<GLPrimitiveAssembly>(device_ctx_,
                                               resource_tracking_string,
                                               topology,
                                               material,
                                               vbo_layout_attr_to_shader_attr_map,
                                               ibo);
}

PrimitiveAssemblyUqPtr GLResourceManager::createPrimitiveAssembly(
    std::string_view resource_tracking_string,
    const PrimitiveTopology topology,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
    const VboLayoutAttrToShaderAttrMap& instances_attr_map,
    const uint32_t num_instances_per_attr,
    const IndexBuffer* instanced_ibo) const {
  return std::make_unique<GLPrimitiveAssembly>(device_ctx_,
                                               resource_tracking_string,
                                               topology,
                                               material,
                                               instanced_attr_map,
                                               instances_attr_map,
                                               num_instances_per_attr,
                                               instanced_ibo);
}

MaterialUqPtr GLResourceManager::createMaterial(std::string_view resource_tracking_string,
                                                ShaderCacheShPtrVector& caches) const {
  return std::make_unique<GLMaterial>(device_ctx_, resource_tracking_string, caches);
}

MaterialUqPtr GLResourceManager::cloneMaterial(const Material& material_to_clone) const {
  return std::make_unique<GLMaterial>(device_ctx_, material_to_clone);
}

}  // namespace GL
}  // namespace gfx
