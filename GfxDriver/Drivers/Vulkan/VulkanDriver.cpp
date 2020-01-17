#include "GfxDriver/Drivers/Vulkan/VulkanDriver.h"

#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/RenderError.h"

namespace GfxDriver {

VulkanDriver::VulkanDriver() : platform_(std::make_unique<VulkanPlatform>(*this)) {
  CHECK(platform_);

  shader_preamble_str_ =
      "#version 450\n#extension GL_ARB_separate_shader_objects : enable\n";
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
  switch (capability) {
    case DriverCapability::kNoError:
    case DriverCapability::kSpirV:
    case DriverCapability::kDeviceUUID:
    case DriverCapability::kPipelineStats:
    case DriverCapability::kExternalMemoryObject:
    case DriverCapability::kExternalSemaphore:
      return true;
    case DriverCapability::kShaderAtomicCounter:
      // We can't check this at the driver level, as it's a device extension,
      // so just return true and filter during device enumeration
      return true;
    default:
      return false;
  }
}

// From BaseDriver
DeviceContextUqPtr VulkanDriver::createDeviceContextInternal(
    const omnisci::UUID& uuid,
    const DeviceId gpu_id,
    const BaseDriver& driver,
    const ShaderManager& shader_mgr) {
  return platform_->createDeviceContext(uuid, gpu_id);
}

std::string_view VulkanDriver::getShaderTypeDefinesMacro() const {
  static std::string type_defines_macro;
  return type_defines_macro;
}

std::string_view VulkanDriver::getShaderExtensionStr() const {
  return shader_preamble_str_;
}

}  // namespace GfxDriver
