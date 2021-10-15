#include "GfxDriver/Drivers/Vulkan/VulkanDriver.h"

#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/RenderError.h"

namespace gfx {

VulkanDriver::VulkanDriver(GfxUsage usage)
    : platform_(std::make_unique<VulkanPlatform>(*this, usage)) {
  CHECK(platform_);
}

VulkanDriver::~VulkanDriver() {
  platform_ = nullptr;
}

uint32_t VulkanDriver::getNumGpus() const {
  return platform_->getNumGpus();
}

std::vector<omnisci::UUID> VulkanDriver::getUUIDs() const {
  return platform_->getUUIDs();
}

bool VulkanDriver::queryCapability(const DriverCapability capability) const {
  auto device_bits = platform_->getHomogeneousCapabilityBits();
  switch (capability) {
    case DriverCapability::kBufferMemoryExport:
      return any_bits_set(device_bits & DeviceCapabilityBits::kBufferMemoryExport);
    case DriverCapability::kImageMemoryExport:
      return any_bits_set(device_bits & DeviceCapabilityBits::kImageMemoryExport);
    case DriverCapability::kSubgroupVote:
      return any_bits_set(device_bits & DeviceCapabilityBits::kSubgroupVote);
    case DriverCapability::kSubgroupBallot:
      return any_bits_set(device_bits & DeviceCapabilityBits::kSubgroupBallot);
    case DriverCapability::kSubgroupArithmetic:
      return any_bits_set(device_bits & DeviceCapabilityBits::kSubgroupArithmetic);
    case DriverCapability::kSubgroupExtendedTypes:
      return any_bits_set(device_bits & DeviceCapabilityBits::kSubgroupExtendedTypes);
    case DriverCapability::kMeshShaders:
      return any_bits_set(device_bits & DeviceCapabilityBits::kMeshShaders);
    case DriverCapability::kTaskShaders:
      return any_bits_set(device_bits & DeviceCapabilityBits::kTaskShaders);
    default:
      return false;
  }
}

// From BaseDriver
DeviceContextUqPtr VulkanDriver::createDeviceContextInternal(const omnisci::UUID& uuid,
                                                             const DeviceId gpu_id) {
  return platform_->createDeviceContext(uuid, gpu_id);
}

VulkanDebugUtils& VulkanDriver::getDebugUtils() const {
  return platform_->getDebugUtils();
}

}  // namespace gfx
