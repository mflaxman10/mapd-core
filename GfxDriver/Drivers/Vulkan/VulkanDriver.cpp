#include "VulkanDriver.h"
#include "Instance.h"
#include "Platform.h"

#include "../../RenderError.h"

namespace GfxDriver {
namespace Vulkan {

VulkanDriver::VulkanDriver() {
  _platformPtr = std::make_unique<Platform>();
  CHECK(_platformPtr);

  _instancePtr = _platformPtr->createInstance();

  _shaderPreambleStr =
      "#version 450\n#extension GL_ARB_separate_shader_objects : enable\n";
}

VulkanDriver::~VulkanDriver() {
  _platformPtr->destroyInstance(std::move(_instancePtr));
  _platformPtr = nullptr;
}

uint32_t VulkanDriver::getNumGpus() const {
  return _instancePtr->getNumGpus();
}

bool VulkanDriver::queryCapability(const DriverCapability cap) const {
  switch (cap) {
    case DriverCapability::Int64VertexAttribs:
    case DriverCapability::NoError:
    case DriverCapability::SpirV:
    case DriverCapability::PipelineStats:
    case DriverCapability::ExternalMemoryObject:
    case DriverCapability::ExternalSemaphore:
      return true;
    case DriverCapability::ShaderAtomicCounter:
      return false;
    default:
      return false;
  }
}

// From BaseDriver
DeviceContextShPtr VulkanDriver::_createDeviceContext(
    const BaseDriverShPtr prnt,
    const Settings::WindowSettings& windowSettings,
    const Settings::RendererSettings& rendererSettings) {
  return nullptr;
}

std::string VulkanDriver::_getShaderTypeDefinesMacro() const {
  return std::string();
}

std::string VulkanDriver::_getShaderExtensionStr() const {
  return _shaderPreambleStr;
}

// VulkanDriver
void VulkanDriver::_initializePlatform() {}

}  // namespace Vulkan
}  // namespace GfxDriver
