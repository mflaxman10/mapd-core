#include "GfxDriver/Drivers/Vulkan/Pipeline/Utils.h"

#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Pipeline/PushConstantRanges.h"
#include "Logger/Logger.h"

namespace gfx {

std::vector<VkPushConstantRange> push_constant_ranges_to_vk_push_constant_ranges(
    const PushConstantRanges& ranges) {
  std::vector<VkPushConstantRange> vk_ranges;
  ranges.visit([&](const auto& range) {
    VkPushConstantRange vk_range = {};
    vk_range.stageFlags = shader_stage_bits_to_vk_shader_stage_flag(range.shader_stages);
    vk_range.offset = range.offset;
    vk_range.size = range.size;
    vk_ranges.push_back(vk_range);
  });

  return vk_ranges;
}

std::ostream& operator<<(std::ostream& os, const VkDescriptorType value) {
  switch (value) {
    case VK_DESCRIPTOR_TYPE_SAMPLER:
      os << "Sampler";
      break;
    case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
      os << "Combined Image Sampler";
      break;
    case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
      os << "Sampled Image";
      break;
    case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
      os << "Storage Image";
      break;
    case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
      os << "Uniform Texel Buffer";
      break;
    case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
      os << "Storage Texel Buffer";
      break;
    case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
      os << "Uniform Buffer";
      break;
    case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
      os << "Storage Buffer";
      break;
    case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
      os << "Uniform Buffer Dynamic";
      break;
    case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:
      os << "Storage Buffer Dynamic";
      break;
    case VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT:
      os << "Input Attachment";
      break;
    case VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK_EXT:
      os << "Inline Uniform Block";
      break;
    case VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR:
      os << "Acceleration Structure KHR";
      break;
    case VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_NV:
      os << "Acceleration Structure NV";
      break;
    case VK_DESCRIPTOR_TYPE_MUTABLE_VALVE:
      os << "Descriptor Mutable Valve";
      break;
    case VK_DESCRIPTOR_TYPE_MAX_ENUM:
      UNREACHABLE();
      break;
  }
  return os;
}

}  // namespace gfx
