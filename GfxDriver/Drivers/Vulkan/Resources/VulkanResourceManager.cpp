#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"

#include <iostream>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanComputePipeline.h"
#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanMaterial.h"
#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanPipeline.h"
#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanPrimitiveAssembly.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanFramebuffer.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanHostVisibleBufferWrapper.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanPixelBuffer2d.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanRenderPass.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanShaderModule.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2dArray.h"

namespace gfx {

VulkanResourceManager::VulkanResourceManager(const DeviceContext& device_ctx,
                                             const ShaderManager& shader_mgr)
    : ResourceManager(device_ctx, shader_mgr)
    , vulkan_device_ctx_{*static_cast<const VulkanDeviceContext*>(&device_ctx)} {}

resource_ptr<VulkanShaderModule> VulkanResourceManager::createShaderModule(
    std::string_view resource_tracking_string,
    ShaderCacheShPtr& cache) {
  auto r(std::make_unique<VulkanShaderModule>(device_ctx_, resource_tracking_string));
  r->initResource(cache);
  return make_resource_ptr<VulkanShaderModule>(addResource(std::move(r)));
}

resource_ptr<VulkanShaderModule> VulkanResourceManager::cloneShaderModuleFrom(
    const VulkanShaderModule* src_shader_program) {
  auto src_vk_shader_module = static_cast<const VulkanShaderModule*>(src_shader_program);
  auto r(std::make_unique<VulkanShaderModule>(
      device_ctx_, src_vk_shader_module->getTrackingData().origin));
  src_vk_shader_module->cloneTo(*r);
  return make_resource_ptr<VulkanShaderModule>(addResource(std::move(r)));
}

void VulkanResourceManager::destroyShaderModule(
    resource_ptr<VulkanShaderModule> shader_module) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(shader_module), ResourceType::kShaderModule);
}

resource_ptr<RenderPass> VulkanResourceManager::createRenderPass(
    std::string_view resource_tracking_string,
    const Framebuffer::Layout& framebuffer_layout,
    RenderPass::ClearBits clear_bits,
    ImageLayout initial_layout,
    ImageLayout final_layout,
    const std::vector<SubpassDescriptor>& subpass_descriptors,
    const AttachmentToImageLayoutMap& unused_attachment_layouts) {
  auto r(std::make_unique<VulkanRenderPass>(device_ctx_,
                                            resource_tracking_string,
                                            framebuffer_layout,
                                            clear_bits,
                                            initial_layout,
                                            final_layout,
                                            subpass_descriptors,
                                            unused_attachment_layouts));
  return make_resource_ptr<RenderPass>(addResource(std::move(r)));
}

resource_ptr<Framebuffer> VulkanResourceManager::createFramebuffer(
    std::string_view resource_tracking_string,
    const RenderPass& render_pass,
    AttachmentManager& attachment_mgr,
    uint32_t width,
    uint32_t height,
    uint32_t num_samples) {
  auto r(std::make_unique<VulkanFramebuffer>(vulkan_device_ctx_,
                                             resource_tracking_string,
                                             render_pass,
                                             attachment_mgr,
                                             width,
                                             height,
                                             num_samples));
  return make_resource_ptr<Framebuffer>(addResource(std::move(r)));
}

void VulkanResourceManager::destroyFramebuffer(resource_ptr<Framebuffer> framebuffer) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(framebuffer), ResourceType::kFramebuffer);
}

resource_ptr<Buffer> VulkanResourceManager::createBaseBuffer(
    std::string_view resource_tracking_string,
    const BufferCreateInfo& create_info) {
  auto r = std::make_unique<VulkanBaseBuffer>(
      device_ctx_, resource_tracking_string, create_info);
  return make_resource_ptr<Buffer>(addResource(std::move(r)));
}

BufferWrapperUqPtr VulkanResourceManager::createPixelBuffer(
    std::string_view resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 {BufferType::kPixelBuffer,
                                  0,
                                  BufferUsageBits::kTransferDestBit,
                                  BufferAccessType::kHostVisibleCached,
                                  BufferAccessFreq::kDynamic});
  auto buffer_wrapper = std::make_unique<VulkanPixelBuffer2d>(
      std::move(buffer), width, height, pixel_format, nullptr);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

BufferWrapperUqPtr VulkanResourceManager::createPixelBuffer(
    std::string_view resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format,
    void* pixel_data) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 {BufferType::kPixelBuffer,
                                  0,
                                  BufferUsageBits::kTransferDestBit,
                                  BufferAccessType::kHostVisibleCached,
                                  BufferAccessFreq::kDynamic});
  auto buffer_wrapper = std::make_unique<VulkanPixelBuffer2d>(
      std::move(buffer), width, height, pixel_format, pixel_data);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

HostVisibleBufferWrapperUqPtr VulkanResourceManager::convertToHostVisibleBufferImpl(
    BufferWrapperUqPtr source_buffer) {
  return std::make_unique<VulkanHostVisibleBufferWrapper>(std::move(source_buffer));
}

resource_ptr<Texture2d> VulkanResourceManager::createTexture2d(
    std::string_view resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format,
    uint32_t num_samples,
    ImageUsageBits usage_bits,
    TextureSamplerState sampler_state,
    const void* pixel_data) {
  auto r(std::make_unique<VulkanTexture2d>(device_ctx_,
                                           resource_tracking_string,
                                           width,
                                           height,
                                           pixel_format,
                                           num_samples,
                                           usage_bits,
                                           std::move(sampler_state),
                                           pixel_data));
  return make_resource_ptr<Texture2d>(addResource(std::move(r)));
}

resource_ptr<Texture2dArray> VulkanResourceManager::createTexture2dArray(
    std::string_view resource_tracking_string,
    uint32_t width,
    uint32_t height,
    uint32_t depth,
    PixelFormat pixel_format,
    uint32_t num_samples,
    ImageUsageBits usage_bits,
    TextureSamplerState sampler_state) {
  auto r(std::make_unique<VulkanTexture2dArray>(device_ctx_,
                                                resource_tracking_string,
                                                width,
                                                height,
                                                depth,
                                                pixel_format,
                                                num_samples,
                                                usage_bits,
                                                std::move(sampler_state)));
  return make_resource_ptr<Texture2dArray>(addResource(std::move(r)));
}

resource_ptr<Pipeline> VulkanResourceManager::createPipeline(
    std::string_view resource_tracking_string,
    const PipelineDescriptor* pipeline_descriptor,
    const Material* material,
    const PrimitiveAssembly* primitive_assembly) {
  auto r(std::make_unique<VulkanPipeline>(device_ctx_,
                                          resource_tracking_string,
                                          pipeline_descriptor,
                                          material,
                                          primitive_assembly));
  return make_resource_ptr<Pipeline>(addResource(std::move(r)));
}

resource_ptr<Pipeline> VulkanResourceManager::createComputePipeline(
    std::string_view resource_tracking_string,
    const Material* material) {
  auto r(std::make_unique<VulkanComputePipeline>(
      device_ctx_, resource_tracking_string, material));
  return make_resource_ptr<Pipeline>(addResource(std::move(r)));
}

PrimitiveAssemblyUqPtr VulkanResourceManager::createPrimitiveAssembly(
    std::string_view resource_tracking_string,
    const PrimitiveTopology topology,
    const Material& material,
    const PrimitiveAssemblyAttrInfo& attr_info,
    const IndexBuffer* ibo) const {
  return std::make_unique<VulkanPrimitiveAssembly>(
      device_ctx_, resource_tracking_string, topology, material, attr_info, ibo);
}

PrimitiveAssemblyUqPtr VulkanResourceManager::createPrimitiveAssembly(
    std::string_view resource_tracking_string,
    const PrimitiveTopology topology,
    const Material& material,
    const PrimitiveAssemblyAttrInfo& instanced_attr_info,
    const PrimitiveAssemblyAttrInfo& instances_attr_info,
    const uint32_t num_instances_per_attr,
    const IndexBuffer* instanced_ibo) const {
  return std::make_unique<VulkanPrimitiveAssembly>(device_ctx_,
                                                   resource_tracking_string,
                                                   topology,
                                                   material,
                                                   instanced_attr_info,
                                                   instances_attr_info,
                                                   num_instances_per_attr,
                                                   instanced_ibo);
}

MaterialUqPtr VulkanResourceManager::createMaterial(
    std::string_view resource_tracking_string,
    ShaderCacheShPtrVector& caches) const {
  return std::make_unique<VulkanMaterial>(device_ctx_, resource_tracking_string, caches);
}

MaterialUqPtr VulkanResourceManager::cloneMaterial(
    const Material& material_to_clone) const {
  return std::make_unique<VulkanMaterial>(device_ctx_, material_to_clone);
}

void VulkanResourceManager::logImageResourceDetails() {
  std::cerr << "Vulkan Image Resources for GPU " << getDeviceContext().getGpuId() << ":"
            << std::endl;
  for (auto const& resource : resources_) {
    if (resource.get()) {
      switch (resource->getResourceType()) {
        case ResourceType::kTexture2d: {
          auto const* texture = static_cast<VulkanTexture2d*>(resource.get());
          auto const vk_image = texture->getImage();
          auto layout = getImageLayoutManager().getCurrentLayout(vk_image);
          std::cerr << "  VkImage " << std::hex << vk_image << std::dec << ", '"
                    << texture->getTrackingData().origin << "' (single), format "
                    << texture->getPixelFormat() << ", size " << texture->getWidth()
                    << "x" << texture->getHeight() << ", layout " << layout << std::endl;
        } break;
        case ResourceType::kTexture2dArray: {
          auto const* texture_array = static_cast<VulkanTexture2dArray*>(resource.get());
          auto const vk_image = texture_array->getImage();
          auto layout = getImageLayoutManager().getCurrentLayout(vk_image);
          std::cerr << "  VkImage " << std::hex << vk_image << std::dec << ", '"
                    << texture_array->getTrackingData().origin << "' (array), format "
                    << texture_array->getPixelFormat() << ", size "
                    << texture_array->getWidth() << "x" << texture_array->getHeight()
                    << "x" << texture_array->getDepth() << ", layout " << layout
                    << std::endl;
        } break;
        default:
          break;
      }
    }
  }
}

}  // namespace gfx
