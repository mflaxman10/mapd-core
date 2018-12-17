#include "DriverInstance.h"
#include "DeviceContext.h"

#include "Settings/RendererSettings.h"
#include "Settings/WindowSettings.h"

#include "ShaderCompiler/Builder.h"

#ifdef MAPDGL
#include "Drivers/GL/GLResourceManager.h"
#include "Drivers/GL/OpenGLContext.h"
#include "Drivers/GL/OpenGLDriver.h"
#endif

#ifdef HAVE_VULKAN
#include "Drivers/Vulkan/VulkanDriver.h"
#endif

namespace GfxDriver {

using Settings::RendererSettings;
using Settings::WindowSettings;

// store the main thread id for comparison as GLDevices
// must be created on the main thread
const std::thread::id DriverInstance::_mainThread = std::this_thread::get_id();

DriverInstance::DriverInstance(DriverType type,
                               ShaderCompiler::BuilderShPtr shaderBuilder,
                               uint32_t start_gpu)
    : _driverPtr(nullptr), _shaderBuilder(shaderBuilder) {
  if (std::this_thread::get_id() != _mainThread) {
    THROW_RUNTIME_EX("A GLDevice instance can only be created on the main thread");
  }

  CHECK(shaderBuilder != nullptr);

  switch (type) {
    case DriverType::OpenGL:
#ifdef MAPDGL
      _driverPtr = std::make_unique<GL::OpenGLDriver>(start_gpu);
#else
      THROW_RUNTIME_EX("OpenGL is not supported in this build");
#endif
      break;

    case DriverType::Vulkan:
#ifdef HAVE_VULKAN
      _driverPtr = std::make_unique<Vulkan::VulkanDriver>();
#else
      THROW_RUNTIME_EX("Vulkan is not supported in this build");
#endif
      break;
    default:
      THROW_RUNTIME_EX("Unknown GfxDriver type " +
                       std::to_string(static_cast<int>(type)));
  }
  LOG(INFO) << "Using GfxDriver: " << _driverPtr->getName() << ".";

  shaderBuilder->init(_driverPtr->_getShaderTypeDefinesMacro(),
                      _driverPtr->_getShaderExtensionStr());
}

DriverInstance::~DriverInstance() {}

bool DriverInstance::queryCapability(DriverCapability cap) const {
  CHECK(_driverPtr != nullptr);
  return _driverPtr->queryCapability(cap);
}

std::string DriverInstance::getName() const {
  CHECK(_driverPtr != nullptr);
  return _driverPtr->getName();
}

uint32_t DriverInstance::getNumGpus() const {
  CHECK(_driverPtr != nullptr);
  return _driverPtr->getNumGpus();
}

DeviceContextShPtr DriverInstance::createDeviceContext(
    const WindowSettings& windowSettings,
    const RendererSettings& rendererSettings) {
  CHECK(_driverPtr != nullptr);

  auto deviceContextPtr =
      _driverPtr->_createDeviceContext(*_driverPtr, windowSettings, rendererSettings);

  RUNTIME_EX_ASSERT(deviceContextPtr != nullptr, "Failed to create DeviceContext");

  deviceContextPtr->_setShaderBuilder(_shaderBuilder);
  deviceContextPtr->_createResourceManager();

  return deviceContextPtr;
}

}  // namespace GfxDriver
