#pragma once

#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDebugUtils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanPlatform.h"

namespace gfx {

/**
 * Vulkan driver implementation
 * */
class VulkanDriver : public BaseDriver {
 public:
  explicit VulkanDriver(GfxUsage usage, uint32_t command_timeout);
  ~VulkanDriver() override;

  // from BaseDriver
  std::string_view getName() const final { return "Vulkan"; }
  DriverType getDriverType() const final { return DriverType::kVulkan; }

  uint32_t getNumGpus() const final;
  bool queryCapabilities(const DeviceCapabilityBits capabilities) const final;
  const DeviceLimits& getLimits() const final;

  VulkanDebugUtils& getDebugUtils() const;

 private:
  // From BaseDriver
  std::vector<omnisci::UUID> getUUIDs() const override;

  DeviceContextUqPtr createDeviceContextInternal(const omnisci::UUID& uuid,
                                                 const DeviceId gpu_id) final;

  std::unique_ptr<VulkanPlatform> platform_;
};

}  // namespace gfx
