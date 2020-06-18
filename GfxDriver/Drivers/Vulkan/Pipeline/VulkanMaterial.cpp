#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanMaterial.h"

#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanShaderModule.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/ShaderStorageBuffer.h"
#include "GfxDriver/Resources/UniformBuffer.h"

namespace gfx {

VulkanMaterial::VulkanMaterial(const DeviceContext& device_ctx,
                               std::string_view resource_tracking_string,
                               ShaderCacheShPtrVector& caches)
    : Material(device_ctx, resource_tracking_string, caches)
    , descriptor_set_layout_{VK_NULL_HANDLE}
    , descriptor_pool_{VK_NULL_HANDLE}
    , descriptor_set_{VK_NULL_HANDLE} {
  createShaderModules();
  initVulkanStuff();
}

VulkanMaterial::VulkanMaterial(const DeviceContext& device_ctx,
                               const Material& material_to_clone)
    : Material(device_ctx, material_to_clone)
    , descriptor_set_layout_{VK_NULL_HANDLE}
    , descriptor_pool_{VK_NULL_HANDLE}
    , descriptor_set_{VK_NULL_HANDLE} {
  createShaderModules();
  initVulkanStuff();
}

VulkanMaterial::~VulkanMaterial() {
  destroyVulkanStuff();
  destroyShaderModules();
}

void VulkanMaterial::createShaderModules() {
  auto& vk_rsrc_mgr =
      static_cast<VulkanResourceManager&>(device_ctx_.getResourceManager());

  for (auto& cache : caches_) {
    auto shader_stage = cache->getShaderStage();
    CHECK(shader_stage_modules_.find(shader_stage) == shader_stage_modules_.end())
        << "Found duplicate ShaderStage (" << to_string(shader_stage) << ")";
    auto shader_module_resource_tracking_string =
        resource_tracking_string_ + " (" + to_string(shader_stage) + ")";
    shader_stage_modules_[shader_stage] =
        vk_rsrc_mgr.createShaderModule(shader_module_resource_tracking_string, cache);
  }
}

void VulkanMaterial::destroyShaderModules() {
  auto& vk_rsrc_mgr =
      static_cast<VulkanResourceManager&>(device_ctx_.getResourceManager());

  for (auto& shader_stage_and_module : shader_stage_modules_) {
    auto& shader_module = shader_stage_and_module.second;
    vk_rsrc_mgr.destroyShaderModule(std::move(shader_module));
  }
  shader_stage_modules_.clear();
}

namespace {

VkShaderStageFlagBits shader_stage_to_vk_shader_stage_flag(ShaderStage shader_stage) {
  switch (shader_stage) {
    case ShaderStage::kVertex:
      return VK_SHADER_STAGE_VERTEX_BIT;
    case ShaderStage::kFragment:
      return VK_SHADER_STAGE_FRAGMENT_BIT;
    case ShaderStage::kGeometry:
      return VK_SHADER_STAGE_GEOMETRY_BIT;
    case ShaderStage::kTessControl:
    case ShaderStage::kTessEval:
    case ShaderStage::kCompute:
      CHECK(false) << "Unsupported Shader Stage!";
  }
  return VK_SHADER_STAGE_FLAG_BITS_MAX_ENUM;
}

}  // namespace

void VulkanMaterial::initVulkanStuff() {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  VkResult result{VK_SUCCESS};

  //
  // build descriptor set layout
  //

  std::vector<VkDescriptorSetLayoutBinding> layout_bindings;

  std::array<VkDescriptorPoolSize, 4> pool_sizes{
      {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 0},
       {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 0},
       {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 0},
       {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 0}}};

  for (auto const& cache : caches_) {
    auto const& shader_stage = cache->getShaderStage();
    auto const& reflection = cache->getReflection();

    auto stage_flag = shader_stage_to_vk_shader_stage_flag(shader_stage);

    // get names
    auto const uniform_buffer_names = reflection.getAllUniformBufferNames();
    auto const shader_storage_buffer_names = reflection.getAllShaderStorageBufferNames();
    auto const sampler_names = reflection.getAllSamplerNames();
    auto const storage_image_names = reflection.getAllStorageImageNames();

    // helper lambda
    auto add_layout_binding_for = [&layout_bindings, stage_flag](
                                      int binding, VkDescriptorType descriptor_type) {
      VkDescriptorSetLayoutBinding layout_binding = {};
      layout_binding.binding = binding;
      layout_binding.descriptorType = descriptor_type;
      layout_binding.descriptorCount = 1;
      layout_binding.stageFlags = stage_flag;
      layout_bindings.push_back(layout_binding);
    };

    // do uniform buffers
    for (auto const& name : uniform_buffer_names) {
      auto binding = reflection.getUniformBufferBinding(name);
      add_layout_binding_for(binding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
      pool_sizes[0].descriptorCount++;
    }

    // do shader storage buffers
    for (auto const& name : shader_storage_buffer_names) {
      auto binding = reflection.getShaderStorageBufferBinding(name);
      add_layout_binding_for(binding, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
      pool_sizes[1].descriptorCount++;
    }

    // do samplers
    for (auto const& name : sampler_names) {
      auto binding = reflection.getSamplerBinding(name);
      add_layout_binding_for(binding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
      pool_sizes[2].descriptorCount++;
    }

    // do storage images
    for (auto const& name : storage_image_names) {
      auto binding = reflection.getStorageImageBinding(name);
      add_layout_binding_for(binding, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
      pool_sizes[3].descriptorCount++;
    }
  }

  // build create info
  VkDescriptorSetLayoutCreateInfo layout_ci = {};
  layout_ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  layout_ci.bindingCount = static_cast<uint32_t>(layout_bindings.size());
  layout_ci.pBindings = layout_bindings.data();

  // create the layout
  result = vkCreateDescriptorSetLayout(
      vk_device.getHandle(), &layout_ci, nullptr, &descriptor_set_layout_);
  CHECK_VKRESULT(result, "creating descriptor set layout");

  //
  // descriptor pool
  //

  VkDescriptorPoolCreateInfo pool_ci = {};
  pool_ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_ci.poolSizeCount = static_cast<uint32_t>(pool_sizes.size());
  pool_ci.pPoolSizes = pool_sizes.data();
  pool_ci.maxSets = 1;

  result =
      vkCreateDescriptorPool(vk_device.getHandle(), &pool_ci, nullptr, &descriptor_pool_);
  CHECK_VKRESULT(result, "creating descriptor pool");

  //
  // descriptor set
  //

  VkDescriptorSetAllocateInfo alloc_info = {};
  alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  alloc_info.descriptorPool = descriptor_pool_;
  alloc_info.descriptorSetCount = 1;
  alloc_info.pSetLayouts = &descriptor_set_layout_;

  result = vkAllocateDescriptorSets(vk_device.getHandle(), &alloc_info, &descriptor_set_);
  CHECK_VKRESULT(result, "creating descriptor set");
}

void VulkanMaterial::destroyVulkanStuff() {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  // forget descriptor set
  descriptor_set_ = VK_NULL_HANDLE;

  // destroy pool
  if (descriptor_pool_) {
    vkDestroyDescriptorPool(vk_device.getHandle(), descriptor_pool_, nullptr);
    descriptor_pool_ = VK_NULL_HANDLE;
  }

  // destroy layout
  if (descriptor_set_layout_) {
    vkDestroyDescriptorSetLayout(vk_device.getHandle(), descriptor_set_layout_, nullptr);
    descriptor_set_layout_ = VK_NULL_HANDLE;
  }
}

void VulkanMaterial::setSamplerAttribute(std::string_view attr_name,
                                         const Texture2d& texture) {
  auto const [texture_unit, array_size] = getSamplerTextureUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, 1);
  addDescriptorSetWriteImage(texture, texture_unit, false);
  // not convinced
  // binding and texture_unit are NOT the same thing
}

void VulkanMaterial::setSamplerAttribute(std::string_view attr_name,
                                         const Texture2dArray& texture_array) {
  auto const [first_texture_unit, array_size] =
      getSamplerTextureUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, 1);
  // incomplete
}

void VulkanMaterial::setSamplerArrayAttribute(
    std::string_view attr_name,
    const std::vector<resource_ptr<Texture2dArray>>& texture_arrays) {
  auto const [first_texture_unit, array_size] =
      getSamplerTextureUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, static_cast<int>(texture_arrays.size()));
  // incomplete
}

void VulkanMaterial::setImageLoadStoreAttribute(std::string_view attr_name,
                                                const Texture2d& texture) {
  auto const [image_unit, array_size] = getStorageImageImageUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, 1);
  addDescriptorSetWriteImage(texture, image_unit, true);
  // binding and image_unit are NOT the same thing
}

void VulkanMaterial::setImageLoadStoreAttribute(std::string_view attr_name,
                                                const Texture2dArray& texture_array) {
  auto const [first_image_unit, array_size] =
      getStorageImageImageUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, 1);
  // incomplete
}

void VulkanMaterial::setImageLoadStoreAttribute(std::string_view attr_name,
                                                const std::vector<Texture2d*>& textures) {
  auto const [first_image_unit, array_size] =
      getStorageImageImageUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, static_cast<int>(textures.size()));
  // incomplete
}

void VulkanMaterial::bindShaderStorageBufferToBlock(std::string_view block_name,
                                                    const ShaderStorageBuffer* ssbo) {
  for (auto const& cache : caches_) {
    auto const& reflection = cache->getReflection();
    auto buffer_binding = reflection.getShaderStorageBufferBinding(block_name);
    if (buffer_binding >= 0) {
      addDescriptorSetWriteBuffer(ssbo, buffer_binding);
      return;
    }
  }
  THROW_RUNTIME_EX("Shader Storage Block '" + std::string(block_name) +
                   "' does not exist in shader. Cannot get binding.");
}

VkShaderModule VulkanMaterial::getShaderModule(ShaderStage shader_stage) const {
  auto const itr = shader_stage_modules_.find(shader_stage);
  if (itr != shader_stage_modules_.end()) {
    return reinterpret_cast<VkShaderModule>(itr->second->getResourceHandle());
  }
  return VK_NULL_HANDLE;
}

const char* VulkanMaterial::getEntryPoint(ShaderStage shader_stage) const {
  auto const itr = shader_stage_modules_.find(shader_stage);
  CHECK(itr != shader_stage_modules_.end());
  CHECK(itr->second->cache_);
  return itr->second->cache_->getEntryPoint().c_str();
}

VkDescriptorSetLayout VulkanMaterial::getDescriptorSetLayout() const {
  CHECK(descriptor_set_layout_);
  return descriptor_set_layout_;
}

const std::vector<VkWriteDescriptorSet>& VulkanMaterial::getDescriptorSetWriters() const {
  return descriptor_set_writers_;
}

void VulkanMaterial::clearDescriptorSetWriters() {
  descriptor_set_writers_.clear();
  descriptor_set_writer_buffer_infos_.clear();
  descriptor_set_writer_image_infos_.clear();
}

void VulkanMaterial::addDescriptorSetWriteBuffer(const BufferWrapper* buffer,
                                                 int binding) {
  VkDescriptorBufferInfo buffer_info = {};
  buffer_info.buffer = reinterpret_cast<VkBuffer>(buffer->getResourceHandle());
  buffer_info.offset = 0;
  buffer_info.range = buffer->getNumBytes();

  descriptor_set_writer_buffer_infos_.push_back(buffer_info);

  VkWriteDescriptorSet writer = {};
  writer.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  writer.dstSet = descriptor_set_;
  writer.dstBinding = binding;
  writer.dstArrayElement = 0;
  switch (buffer->getType()) {
    case BufferType::kShaderStorageBuffer:
      writer.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      break;
    case BufferType::kUniformBuffer:
      writer.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
      break;
    default:
      CHECK(false) << "Unsupported Buffer Type";
  }
  writer.descriptorCount = 1;
  writer.pBufferInfo = &descriptor_set_writer_buffer_infos_.back();
  writer.pImageInfo = nullptr;
  writer.pTexelBufferView = nullptr;

  descriptor_set_writers_.push_back(writer);
}

void VulkanMaterial::addDescriptorSetWriteImage(const Texture2d& image,
                                                int binding,
                                                bool as_storage_image) {
  auto vk_image = static_cast<const VulkanTexture2d&>(image);

  VkDescriptorImageInfo image_info = {};
  image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;  // ?
  image_info.imageView = vk_image.getImageView();
  image_info.sampler = vk_image.getSampler();

  descriptor_set_writer_image_infos_.push_back(image_info);

  VkWriteDescriptorSet writer = {};
  writer.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  writer.dstSet = descriptor_set_;
  writer.dstBinding = binding;
  writer.dstArrayElement = 0;
  writer.descriptorType = as_storage_image ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
                                           : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  writer.descriptorCount = 1;
  writer.pBufferInfo = nullptr;
  writer.pImageInfo = &descriptor_set_writer_image_infos_.back();
  writer.pTexelBufferView = nullptr;

  descriptor_set_writers_.push_back(writer);
}

}  // namespace gfx
