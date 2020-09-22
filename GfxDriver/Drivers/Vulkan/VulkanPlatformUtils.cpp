#include "GfxDriver/Drivers/Vulkan/VulkanPlatformUtils.h"

#include <sstream>

#include <vulkan/vulkan.h>

#include "Logger/Logger.h"

namespace gfx {

std::string vulkan_version_to_string(uint32_t version) {
  std::stringstream stream;
  stream << VK_VERSION_MAJOR(version) << "." << VK_VERSION_MINOR(version) << "."
         << VK_VERSION_PATCH(version);
  return stream.str();
}

NvidiaDriverVersion unpack_nvidia_driver_version(uint32_t packed) {
  return {(packed >> 22) & 0x3ff, (packed >> 14) & 0x0ff, (packed >> 6) & 0x0ff};
}

std::string nvidia_driver_version_to_string(uint32_t version) {
  std::stringstream stream;
  auto [major, minor, patch] = unpack_nvidia_driver_version(version);
  stream << major << '.' << +minor << '.' << +patch;
  return stream.str();
}

std::string vk_driver_id_to_string(VkDriverIdKHR id) {
  static_assert(VK_DRIVER_ID_END_RANGE_KHR == VK_DRIVER_ID_BROADCOM_PROPRIETARY_KHR,
                "VkDriverIdKHR enum has changed");
  using e = VkDriverIdKHR;  // VkDriverId in Vulkan 1.2 SDK
  switch (id) {
    case e::VK_DRIVER_ID_AMD_PROPRIETARY_KHR:
      return "AMD Proprietary";
    case e::VK_DRIVER_ID_AMD_OPEN_SOURCE_KHR:
      return "AMD Open Source";
    case e::VK_DRIVER_ID_MESA_RADV_KHR:
      return "Mesa RadV";
    case e::VK_DRIVER_ID_NVIDIA_PROPRIETARY_KHR:
      return "Nvidia Proprietary";
    case e::VK_DRIVER_ID_INTEL_PROPRIETARY_WINDOWS_KHR:
      return "Intel Proprietary Window";
    case e::VK_DRIVER_ID_INTEL_OPEN_SOURCE_MESA_KHR:
      return "Intel Open Source Mesa";
    case e::VK_DRIVER_ID_IMAGINATION_PROPRIETARY_KHR:
      return "Imagination Proprietary";
    case e::VK_DRIVER_ID_QUALCOMM_PROPRIETARY_KHR:
      return "Qualcomm Proprietary";
    case e::VK_DRIVER_ID_ARM_PROPRIETARY_KHR:
      return "Arm Proprietary";
    case e::VK_DRIVER_ID_GOOGLE_SWIFTSHADER_KHR:
      return "Google Swiftshader";
    case e::VK_DRIVER_ID_GGP_PROPRIETARY_KHR:
      return "GGP Proprietary";
    case e::VK_DRIVER_ID_BROADCOM_PROPRIETARY_KHR:
      return "Broadcomm Proprietary";
    default:
      return {};
  }
  UNREACHABLE();
  return {};
}

struct VkStructChainBuilder::VkStructureHeader {
  VkStructureType sType;
  VkStructureHeader* pNext;
};

VkStructChainBuilder::VkStructChainBuilder(VkStructureType type, void* header)
    : next_ptr_{nullptr} {
  VkStructureHeader* s = static_cast<VkStructChainBuilder::VkStructureHeader*>(header);
  s->sType = type;
  next_ptr_ = &s->pNext;
}

void VkStructChainBuilder::add(VkStructureType type, void* header) {
  VkStructureHeader* s = static_cast<VkStructChainBuilder::VkStructureHeader*>(header);
  s->sType = type;
  if (next_ptr_) {
    *next_ptr_ = s;
  }
  next_ptr_ = &s->pNext;
}

}  // namespace gfx
