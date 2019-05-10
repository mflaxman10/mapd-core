#include "../../DeviceContext.h"

#include "Instance.h"
#include "Platform.h"
#include "VulkanDriver.h"

#include "../../RenderError.h"

namespace GfxDriver {
namespace Vulkan {

VulkanDriver::VulkanDriver(uint32_t start_gpu) {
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

// TODO(scb): temporary stub implementation of DeviceContext, required
// for _createDeviceContext() (unique_ptr needs a complete type).
class VulkanDeviceContextStub : public DeviceContext {
 public:
  explicit VulkanDeviceContextStub(const RendererSettings& settings)
      : DeviceContext(settings) {}
  ~VulkanDeviceContextStub() override {}

  DeviceId getGpuId() const final { return 0; }
  void setClearColor(const ColorRGBA& color) const final {}
  void setClearColor(const std::array<float, 4>& color) const final {}
  void setClearColor(const float r,
                     const float g,
                     const float b,
                     const float a) const final {}
  void setClearDepth(const float depth) const final {}

  void clearColor() const final {}
  void clearDepth() const final {}
  void clearAll() const final {}

 protected:
  void _makeActiveOnCurrentThreadImpl() final {}
  void _makeInactiveImpl() final {}

 private:
  void _createResourceManager(const ShaderManager& shaderMgr) final {}
};

// From BaseDriver
DeviceContextUqPtr VulkanDriver::_createDeviceContext(
    const BaseDriver& driver,
    const Settings::WindowSettings& windowSettings,
    const Settings::RendererSettings& rendererSettings) {
  return std::make_unique<VulkanDeviceContextStub>(rendererSettings);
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
