#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanPipelineDescriptor.h"
#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanPrimitiveAssembly.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanImageSampler.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanImageView.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2dArray.h"

namespace gfx {

VulkanResourceManager::VulkanResourceManager(const DeviceContext& device_ctx,
                                             const ShaderManager& shader_mgr)
    : ResourceManager(device_ctx, shader_mgr) {}

resource_ptr<Buffer> VulkanResourceManager::createBaseBuffer(
    const std::string& resource_tracking_string,
    BufferType buffer_type,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<VulkanBaseBuffer>(
      device_ctx_, buffer_type, access_type, access_freq));
  return make_resource_ptr<Buffer>(addResource(std::move(r), resource_tracking_string));
}

resource_ptr<Buffer> VulkanResourceManager::createBaseBuffer(
    const std::string& resource_tracking_string,
    BufferType buffer_type,
    uint64_t num_bytes,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<VulkanBaseBuffer>(
      device_ctx_, buffer_type, num_bytes, access_type, access_freq));
  return make_resource_ptr<Buffer>(addResource(std::move(r), resource_tracking_string));
}

resource_ptr<Texture2d> VulkanResourceManager::createTexture2d(
    const std::string& resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format,
    uint32_t num_samples,
    TextureSamplerState sampler_state,
    const void* pixel_data) {
  auto r(std::make_unique<VulkanTexture2d>(device_ctx_,
                                           width,
                                           height,
                                           pixel_format,
                                           num_samples,
                                           std::move(sampler_state),
                                           pixel_data));
  return make_resource_ptr<Texture2d>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<Texture2dArray> VulkanResourceManager::createTexture2dArray(
    const std::string& resource_tracking_string,
    uint32_t width,
    uint32_t height,
    uint32_t depth,
    PixelFormat pixel_format,
    uint32_t num_samples,
    TextureSamplerState sampler_state) {
  auto r(std::make_unique<VulkanTexture2dArray>(device_ctx_,
                                                width,
                                                height,
                                                depth,
                                                pixel_format,
                                                num_samples,
                                                std::move(sampler_state)));
  return make_resource_ptr<Texture2dArray>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<ImageView> VulkanResourceManager::createImageView(
    const std::string& resource_tracking_string,
    const Texture2d& image,
    ImageAspect image_aspect) {
  auto r(std::make_unique<VulkanImageView>(image, image_aspect));
  return make_resource_ptr<ImageView>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<ImageView> VulkanResourceManager::createImageView(
    const std::string& resource_tracking_string,
    const Texture2dArray& image_array,
    ImageAspect image_aspect) {
  auto r(std::make_unique<VulkanImageView>(image_array, image_aspect));
  return make_resource_ptr<ImageView>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<ImageSampler> VulkanResourceManager::createImageSampler(
    const std::string& resource_tracking_string,
    const Texture2d& image) {
  auto r(std::make_unique<VulkanImageSampler>(image));
  return make_resource_ptr<ImageSampler>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<ImageSampler> VulkanResourceManager::createImageSampler(
    const std::string& resource_tracking_string,
    const Texture2dArray& image_array) {
  auto r(std::make_unique<VulkanImageSampler>(image_array));
  return make_resource_ptr<ImageSampler>(
      addResource(std::move(r), resource_tracking_string));
}

PrimitiveAssemblyUqPtr VulkanResourceManager::createPrimitiveAssembly(
    const std::string& resource_tracking_string,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    IndexBuffer* ibo) const {
  return std::make_unique<VulkanPrimitiveAssembly>(device_ctx_,
                                                   resource_tracking_string,
                                                   material,
                                                   vbo_layout_attr_to_shader_attr_map,
                                                   ibo);
}

PrimitiveAssemblyUqPtr VulkanResourceManager::createPrimitiveAssembly(
    const std::string& resource_tracking_string,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
    const VboLayoutAttrToShaderAttrMap& instances_attr_map,
    const uint32_t num_instances_per_attr,
    IndexBuffer* instanced_ibo) const {
  return std::make_unique<VulkanPrimitiveAssembly>(device_ctx_,
                                                   resource_tracking_string,
                                                   material,
                                                   instanced_attr_map,
                                                   instances_attr_map,
                                                   num_instances_per_attr,
                                                   instanced_ibo);
}

PipelineDescriptorUqPtr VulkanResourceManager::createPipelineDescriptor() const {
  return std::make_unique<VulkanPipelineDescriptor>();
}

}  // namespace gfx
