#pragma once

#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/Drivers/Vulkan/VulkanPlatform.h"

namespace GfxDriver {

/**
 * Vulkan driver implementation
 * */
class VulkanDriver : public BaseDriver {
 public:
  VulkanDriver();
  ~VulkanDriver() override;

  // from BaseDriver
  std::string_view getName() const final { return "Vulkan"; }

  uint32_t getNumGpus() const final;
  bool queryCapability(const DriverCapability capability) const final;

 private:
  // From BaseDriver
  std::vector<omnisci::UUID> getUUIDs() const;

  DeviceContextUqPtr createDeviceContextInternal(const omnisci::UUID& uuid,
                                                 const DeviceId gpu_id,
                                                 const BaseDriver& driver,
                                                 const ShaderManager& shader_mgr) final;

  std::string_view getShaderTypeDefinesMacro() const final;
  std::string_view getShaderExtensionStr() const final;

  std::string shader_preamble_str_;
  std::unique_ptr<VulkanPlatform> platform_;
};

}  // namespace GfxDriver
