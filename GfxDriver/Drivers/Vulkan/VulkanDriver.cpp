#include "GfxDriver/Drivers/Vulkan/VulkanDriver.h"

#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/RenderError.h"

namespace gfx {

VulkanDriver::VulkanDriver(GfxUsage usage, uint32_t command_timeout)
    : platform_(std::make_unique<VulkanPlatform>(*this, usage, command_timeout)) {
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

bool VulkanDriver::queryCapabilities(const DeviceCapabilityBits capabilities) const {
  return ((platform_->getHomogeneousCapabilityBits() & capabilities) == capabilities);
}

const DeviceLimits& VulkanDriver::getLimits() const {
  return platform_->getHomogenousDeviceLimits();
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
