#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanMaterial.h"

#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanShaderModule.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2dArray.h"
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
  createDescriptorResources();
}

VulkanMaterial::VulkanMaterial(const DeviceContext& device_ctx,
                               const Material& material_to_clone)
    : Material(device_ctx, material_to_clone)
    , descriptor_set_layout_{VK_NULL_HANDLE}
    , descriptor_pool_{VK_NULL_HANDLE}
    , descriptor_set_{VK_NULL_HANDLE} {
  createShaderModules();
  createDescriptorResources();
}

VulkanMaterial::~VulkanMaterial() {
  clearDescriptorSetWriters();
  destroyDescriptorResources();
  destroyShaderModules();
}

void VulkanMaterial::createShaderModules() {
  auto& vk_rsrc_mgr =
      static_cast<VulkanResourceManager&>(device_ctx_.getResourceManager());

  for (auto& cache : shader_caches_) {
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

void VulkanMaterial::clearResourceBindingCache() {
  clearDescriptorSetWriters();
}

void VulkanMaterial::createDescriptorResources() {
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

  for (auto const& cache : shader_caches_) {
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
                                      uint32_t binding,
                                      uint32_t array_size,
                                      VkDescriptorType descriptor_type) {
      // Check if we already have the binding
      auto predicate = [&](auto const& vkbinding) {
        return vkbinding.binding == binding;
      };
      auto itr = std::find_if(layout_bindings.begin(), layout_bindings.end(), predicate);
      if (itr != layout_bindings.end()) {
        // Binding in use, ensure identical type and array_size
        CHECK_EQ(itr->descriptorType, descriptor_type);
        CHECK_EQ(itr->descriptorCount, array_size);
        // Add our stage mask to the existing binding
        itr->stageFlags |= stage_flag;
      } else {
        // Add a new binding
        VkDescriptorSetLayoutBinding layout_binding = {};
        layout_binding.binding = binding;
        layout_binding.descriptorType = descriptor_type;
        layout_binding.descriptorCount = array_size;
        layout_binding.stageFlags = stage_flag;
        layout_bindings.push_back(layout_binding);
      }
    };

    // do uniform buffers
    for (auto const& name : uniform_buffer_names) {
      auto binding = reflection.getUniformBufferBinding(name);
      add_layout_binding_for(binding, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
      pool_sizes[0].descriptorCount++;
    }

    // do shader storage buffers
    for (auto const& name : shader_storage_buffer_names) {
      auto binding = reflection.getShaderStorageBufferBinding(name);
      add_layout_binding_for(binding, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
      pool_sizes[1].descriptorCount++;
    }

    // do samplers
    for (auto const& name : sampler_names) {
      auto binding = reflection.getSamplerBinding(name);
      auto array_size = reflection.getSamplerArraySize(name);
      add_layout_binding_for(
          binding, array_size, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
      pool_sizes[2].descriptorCount++;
    }

    // do storage images
    for (auto const& name : storage_image_names) {
      auto binding = reflection.getStorageImageBinding(name);
      auto array_size = reflection.getStorageImageArraySize(name);
      add_layout_binding_for(binding, array_size, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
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

  // name it
  vk_device.nameVulkanObject(VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT,
                             descriptor_set_layout_,
                             resource_tracking_string_);

  //
  // descriptor pool
  //
  std::vector<VkDescriptorPoolSize> used_pool_sizes;
  for (auto const& pool_size : pool_sizes) {
    if (pool_size.descriptorCount > 0) {
      used_pool_sizes.emplace_back(pool_size);
    }
  }

  if (used_pool_sizes.size()) {
    VkDescriptorPoolCreateInfo pool_ci = {};
    pool_ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_ci.poolSizeCount = static_cast<uint32_t>(used_pool_sizes.size());
    pool_ci.pPoolSizes = used_pool_sizes.data();
    pool_ci.maxSets = 1;

    result = vkCreateDescriptorPool(
        vk_device.getHandle(), &pool_ci, nullptr, &descriptor_pool_);
    CHECK_VKRESULT(result, "creating descriptor pool");

    // name it
    vk_device.nameVulkanObject(
        VK_OBJECT_TYPE_DESCRIPTOR_POOL, descriptor_pool_, resource_tracking_string_);

    //
    // descriptor set
    //

    VkDescriptorSetAllocateInfo alloc_info = {};
    alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    alloc_info.descriptorPool = descriptor_pool_;
    alloc_info.descriptorSetCount = 1;
    alloc_info.pSetLayouts = &descriptor_set_layout_;

    result =
        vkAllocateDescriptorSets(vk_device.getHandle(), &alloc_info, &descriptor_set_);
    CHECK_VKRESULT(result, "creating descriptor set");

    vk_device.nameVulkanObject(
        VK_OBJECT_TYPE_DESCRIPTOR_SET, descriptor_set_, resource_tracking_string_);
  }
}

void VulkanMaterial::destroyDescriptorResources() {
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
  auto const [binding, array_size] = getSamplerBindingAndArraySize(attr_name);
  CHECK_GE(binding, 0);
  CHECK_EQ(array_size, 1);
  auto const& vulkan_texture = static_cast<const VulkanTexture2d&>(texture);
  addDescriptorSetWriteForImage(
      vulkan_texture.getImageView(), vulkan_texture.getSampler(), binding, false);
}

void VulkanMaterial::setSamplerAttribute(std::string_view attr_name,
                                         const Texture2dArray& texture_array) {
  auto const [binding, array_size] = getSamplerBindingAndArraySize(attr_name);
  CHECK_GE(binding, 0);
  CHECK_EQ(array_size, 1);
  auto const& vulkan_texture_array =
      static_cast<const VulkanTexture2dArray&>(texture_array);
  addDescriptorSetWriteForImage(vulkan_texture_array.getImageView(),
                                vulkan_texture_array.getSampler(),
                                binding,
                                false);
}

void VulkanMaterial::setSamplerArrayAttribute(
    std::string_view attr_name,
    const std::vector<resource_ptr<Texture2d>>& textures) {
  auto const [binding, array_size] = getSamplerBindingAndArraySize(attr_name);
  CHECK_GE(binding, 0);
  CHECK_EQ(array_size, static_cast<int>(textures.size()));
  addDescriptorSetWriteForTexture2dVector(textures, binding, false);
}

void VulkanMaterial::setSamplerArrayAttribute(
    std::string_view attr_name,
    const std::vector<resource_ptr<Texture2dArray>>& texture_arrays) {
  auto const [binding, array_size] = getSamplerBindingAndArraySize(attr_name);
  CHECK_GE(binding, 0);
  CHECK_EQ(array_size, static_cast<int>(texture_arrays.size()));
  addDescriptorSetWriteForTexture2dArrayVector(texture_arrays, binding, false);
}

void VulkanMaterial::setImageLoadStoreAttribute(std::string_view attr_name,
                                                const Texture2d& texture) {
  auto const [binding, array_size] = getStorageImageBindingAndArraySize(attr_name);
  CHECK_GE(binding, 0);
  CHECK_EQ(array_size, 1);
  auto const& vulkan_texture = static_cast<const VulkanTexture2d&>(texture);
  addDescriptorSetWriteForImage(
      vulkan_texture.getImageView(), vulkan_texture.getSampler(), binding, true);
}

void VulkanMaterial::setImageLoadStoreAttribute(std::string_view attr_name,
                                                const Texture2dArray& texture_array) {
  auto const [binding, array_size] = getStorageImageBindingAndArraySize(attr_name);
  CHECK_GE(binding, 0);
  CHECK_EQ(array_size, 1);
  auto const& vulkan_texture_array =
      static_cast<const VulkanTexture2dArray&>(texture_array);
  addDescriptorSetWriteForImage(vulkan_texture_array.getImageView(),
                                vulkan_texture_array.getSampler(),
                                binding,
                                true);
}

void VulkanMaterial::bindShaderStorageBufferToBlock(std::string_view block_name,
                                                    const LayoutBuffer* ssbo) {
  CHECK_NE(ssbo->getType(), BufferType::kUniformBuffer);
  for (auto const& cache : shader_caches_) {
    auto const& reflection = cache->getReflection();
    auto binding = reflection.getShaderStorageBufferBinding(block_name);
    if (binding >= 0) {
      addDescriptorSetWriteForBuffer(ssbo, binding);
      return;
    }
  }
  CHECK(false) << "Shader Storage Block '" << block_name << "' does not exist in shader '"
               << resource_tracking_string_ << "'.";
}

void VulkanMaterial::bindExternalUniformBufferToBlock(std::string_view block_name,
                                                      const UniformBuffer* ubo) {
  for (auto const& cache : shader_caches_) {
    auto const& external_uniform_buffer_names = cache->getExternalUniformBufferNames();
    if (external_uniform_buffer_names.find(block_name) !=
        external_uniform_buffer_names.end()) {
      auto const& reflection = cache->getReflection();
      auto binding = reflection.getUniformBufferBinding(block_name);
      if (binding >= 0) {
        addDescriptorSetWriteForBuffer(ubo, binding);
#ifndef NDEBUG
        external_uniform_buffers_bound_.insert(block_name);
#endif
        return;
      }
    }
  }
  CHECK(false) << "Uniform Block '" << block_name << "' does not exist in shader '"
               << resource_tracking_string_ << "' or is not declared as external.";
}

VkShaderModule VulkanMaterial::getShaderModule(ShaderStage shader_stage) const {
  auto const itr = shader_stage_modules_.find(shader_stage);
  if (itr != shader_stage_modules_.end()) {
    return reinterpret_cast<VkShaderModule>(itr->second->getResourceHandle());
  }
  return VK_NULL_HANDLE;
}

const VulkanMaterial::ShaderModuleMap& VulkanMaterial::getShaderModuleMap() const {
  return shader_stage_modules_;
}

const char* VulkanMaterial::getEntryPoint(ShaderStage shader_stage) const {
  auto const itr = shader_stage_modules_.find(shader_stage);
  CHECK(itr != shader_stage_modules_.end());
  CHECK(itr->second->cache_);
  return itr->second->cache_->getEntryPoint().c_str();
}

bool VulkanMaterial::hasFragmentShaderOutputLocation(int location) const {
  auto const itr = shader_stage_modules_.find(ShaderStage::kFragment);
  if (itr != shader_stage_modules_.end()) {
    CHECK(itr->second->cache_);
    return itr->second->cache_->getReflection().hasFragmentShaderOutputLocation(location);
  }
  return false;
}

VkDescriptorSetLayout VulkanMaterial::getDescriptorSetLayout() const {
  CHECK(descriptor_set_layout_);
  return descriptor_set_layout_;
}

const std::vector<VkWriteDescriptorSet>& VulkanMaterial::getDescriptorSetWriters() const {
  return descriptor_set_writers_;
}

void VulkanMaterial::updateDescriptorSets() {
#ifndef NDEBUG
  for (auto const& name : external_uniform_buffer_names_) {
    CHECK(external_uniform_buffers_bound_.find(name) !=
          external_uniform_buffers_bound_.end())
        << "External uniform buffer '" << name << "' is not bound for material '"
        << resource_tracking_string_ << "'";
  }
#endif
  bindLocalUniformBuffers();
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());
  vkUpdateDescriptorSets(vk_device.getHandle(),
                         descriptor_set_writers_.size(),
                         descriptor_set_writers_.data(),
                         0,
                         nullptr);
}

void VulkanMaterial::clearDescriptorSetWriters() {
  descriptor_set_writers_.clear();
  descriptor_set_writer_buffer_infos_.clear();
  descriptor_set_writer_image_infos_.clear();
#ifndef NDEBUG
  external_uniform_buffers_bound_.clear();
#endif
}

VkDescriptorSet VulkanMaterial::getDescriptorSet() const {
  return descriptor_set_;
}

void VulkanMaterial::bindLocalUniformBuffers() {
  for (auto const& binding_and_ubo : local_uniform_buffers_) {
    auto const& binding = binding_and_ubo.first;
    auto const& ubo = binding_and_ubo.second;
    addDescriptorSetWriteForBuffer(ubo.get(), binding);
  }
}

void VulkanMaterial::addDescriptorSetWriteForBuffer(const BufferWrapper* buffer,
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
  writer.dstArrayElement = 0;  // always zero because we only have one set
  switch (buffer->getType()) {
    case BufferType::kShaderStorageBuffer:
    case BufferType::kVertexBuffer:
      writer.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      break;
    case BufferType::kUniformBuffer:
      writer.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
      break;
    default:
      CHECK(false) << "Unsupported Buffer Type";
  }
  writer.descriptorCount = 1;  // one write per buffer_info
  writer.pBufferInfo = &descriptor_set_writer_buffer_infos_.back();
  writer.pImageInfo = nullptr;
  writer.pTexelBufferView = nullptr;

  descriptor_set_writers_.push_back(writer);
}

void VulkanMaterial::addDescriptorSetWriteForImage(VkImageView image_view,
                                                   VkSampler sampler,
                                                   uint32_t binding,
                                                   bool as_storage_image) {
  VkDescriptorImageInfo image_info = {};
  image_info.imageLayout = as_storage_image ? VK_IMAGE_LAYOUT_GENERAL
                                            : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  image_info.imageView = image_view;
  image_info.sampler = as_storage_image ? VK_NULL_HANDLE : sampler;

  descriptor_set_writer_image_infos_.push_back(image_info);

  VkWriteDescriptorSet writer = {};
  writer.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  writer.dstSet = descriptor_set_;
  writer.dstBinding = binding;
  writer.dstArrayElement = 0;  // always zero because we only have one set
  writer.descriptorType = as_storage_image ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
                                           : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  writer.descriptorCount = 1;  // one write per image_info
  writer.pBufferInfo = nullptr;
  writer.pImageInfo = &descriptor_set_writer_image_infos_.back();
  writer.pTexelBufferView = nullptr;

  descriptor_set_writers_.push_back(writer);
}

void VulkanMaterial::addDescriptorSetWriteForTexture2dVector(
    const std::vector<resource_ptr<Texture2d>>& textures,
    uint32_t binding,
    bool as_storage_image) {
  auto first_image_info_index = descriptor_set_writer_image_infos_.size();
  for (auto const& texture : textures) {
    auto const& vulkan_texture = static_cast<const VulkanTexture2d&>(*texture);
    VkDescriptorImageInfo image_info = {};
    image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image_info.imageView = vulkan_texture.getImageView();
    image_info.sampler = as_storage_image ? VK_NULL_HANDLE : vulkan_texture.getSampler();
    descriptor_set_writer_image_infos_.push_back(image_info);
  }

  VkWriteDescriptorSet writer = {};
  writer.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  writer.dstSet = descriptor_set_;
  writer.dstBinding = binding;
  writer.dstArrayElement = 0;  // always zero because we only have one set
  writer.descriptorType = as_storage_image ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
                                           : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;

  writer.descriptorCount = textures.size();
  writer.pBufferInfo = nullptr;
  writer.pImageInfo = &descriptor_set_writer_image_infos_[first_image_info_index];
  writer.pTexelBufferView = nullptr;

  descriptor_set_writers_.push_back(writer);
}

void VulkanMaterial::addDescriptorSetWriteForTexture2dArrayVector(
    const std::vector<resource_ptr<Texture2dArray>>& texture_arrays,
    uint32_t binding,
    bool as_storage_image) {
  auto first_image_info_index = descriptor_set_writer_image_infos_.size();
  for (auto const& texture_array : texture_arrays) {
    auto const& vulkan_texture_array =
        static_cast<const VulkanTexture2dArray&>(*texture_array);
    VkDescriptorImageInfo image_info = {};
    image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image_info.imageView = vulkan_texture_array.getImageView();
    image_info.sampler =
        as_storage_image ? VK_NULL_HANDLE : vulkan_texture_array.getSampler();
    descriptor_set_writer_image_infos_.push_back(image_info);
  }

  VkWriteDescriptorSet writer = {};
  writer.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  writer.dstSet = descriptor_set_;
  writer.dstBinding = binding;
  writer.dstArrayElement = 0;  // always zero because we only have one set
  writer.descriptorType = as_storage_image ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
                                           : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;

  writer.descriptorCount = texture_arrays.size();
  writer.pBufferInfo = nullptr;
  writer.pImageInfo = &descriptor_set_writer_image_infos_[first_image_info_index];
  writer.pTexelBufferView = nullptr;

  descriptor_set_writers_.push_back(writer);
}

}  // namespace gfx
