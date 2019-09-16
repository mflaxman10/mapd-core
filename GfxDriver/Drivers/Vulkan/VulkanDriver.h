#pragma once

#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/Drivers/Vulkan/Types.h"

namespace GfxDriver {
namespace Vulkan {

/**
 * Vulkan driver implementation
 * */
class VulkanDriver : public BaseDriver {
 public:
  VulkanDriver();
  ~VulkanDriver() override;

  // from BaseDriver
  std::string getName() const final { return "Vulkan"; }

  uint32_t getNumGpus() const final;
  bool queryCapability(const DriverCapability capability) const final;

 private:
  // From BaseDriver
  DeviceContextUqPtr createDeviceContext(const BaseDriver& driver, uint32_t gpu_id) final;

  std::string getShaderTypeDefinesMacro() const final;
  std::string getShaderExtensionStr() const final;

  // VulkanDriver
  void initializePlatform();

  std::string shader_preamble_str_;
  PlatformUqPtr platform_;
  InstanceUqPtr instance_;
};

}  // namespace Vulkan
}  // namespace GfxDriver
