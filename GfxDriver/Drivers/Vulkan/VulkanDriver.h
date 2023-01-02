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
  explicit VulkanDriver(GfxUsage usage,
                        uint32_t command_timeout,
                        const WindowSystemCreateInfo* wsi_ci);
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
  std::vector<heavyai::UUID> getUUIDs() const override;

  DeviceContextUqPtr createDeviceContextInternal(const heavyai::UUID& uuid,
                                                 const DeviceId gpu_id) final;

  bool destroyDeviceContextInternal(DeviceContextUqPtr device_ctx) final;

  WindowSystemIntegration* getWSI() const final;

  MemoryUsageInfo getPeakMemoryUsage() const final;

  std::unique_ptr<VulkanPlatform> platform_;
};

}  // namespace gfx
