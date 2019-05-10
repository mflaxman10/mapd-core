#ifndef GFXDRIVER_VULKAN_VULKANDRIVER_H_
#define GFXDRIVER_VULKAN_VULKANDRIVER_H_

#include "../../DriverInstance.h"
#include "Types.h"

namespace GfxDriver {
namespace Vulkan {

/**
 * Vulkan driver implementation
 * */
class VulkanDriver : public BaseDriver {
 public:
  explicit VulkanDriver(uint32_t startGpu);
  ~VulkanDriver() override;

  // from BaseDriver
  std::string getName() const final { return "Vulkan"; }

  uint32_t getNumGpus() const final;
  bool queryCapability(const DriverCapability cap) const final;

  VulkanDriver() = delete;

 private:
  // From BaseDriver
  DeviceContextUqPtr _createDeviceContext(
      const BaseDriver& driver,
      const Settings::WindowSettings& windowSettings,
      const Settings::RendererSettings& rendererSettings) final;

  std::string _getShaderTypeDefinesMacro() const final;
  std::string _getShaderExtensionStr() const final;

  // VulkanDriver
  void _initializePlatform();

  std::string _shaderPreambleStr;

  // Wrapper for Instance and Swapchain
  PlatformUqPtr _platformPtr;
  InstanceUqPtr _instancePtr;
};

}  // namespace Vulkan
}  // namespace GfxDriver

#endif  // GFXDRIVER_VULKAN_VULKANDRIVER_H_