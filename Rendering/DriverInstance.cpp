#include "DriverInstance.h"
#include "DeviceContext.h"

#include "Settings/RendererSettings.h"
#include "Settings/WindowSettings.h"

#include "ShaderCompiler/Builder.h"

#ifdef MAPDGL
#include "Renderer/GL/GLResourceManager.h"
#include "Renderer/GL/OpenGLContext.h"
#include "Renderer/GL/OpenGLDriver.h"
#endif

namespace Rendering {

using Settings::RendererSettings;
using Settings::WindowSettings;

// store the main thread id for comparison as GLDevices
// must be created on the main thread
const std::thread::id DriverInstance::_mainThread = std::this_thread::get_id();

DriverInstance::DriverInstance(DriverType type,
                               ShaderCompiler::BuilderShPtr shaderBuilder)
    : _driverPtr(nullptr), _shaderBuilder(shaderBuilder) {
  if (std::this_thread::get_id() != _mainThread) {
    THROW_RUNTIME_EX("A GLDevice instance can only be created on the main thread");
  }

  CHECK(shaderBuilder != nullptr);

  switch (type) {
    case DriverType::OpenGL:
      _driverPtr = std::make_unique<GL::OpenGLDriver>();
      break;
    case DriverType::Vulkan:
      THROW_RUNTIME_EX("Vulkan is not supported in this build");
      break;
    default:
      THROW_RUNTIME_EX("Unknown GfxDriver type " +
                       std::to_string(static_cast<int>(type)));
  }
  LOG(INFO) << "GfxDriver: " << _driverPtr->_getName() << ".";

  shaderBuilder->init(_driverPtr->_getShaderTypeDefinesMacro(),
                      _driverPtr->_getShaderExtensionStr());
}

DriverInstance::~DriverInstance() {}

bool DriverInstance::queryCapability(DriverCapability cap) const {
  CHECK(_driverPtr != nullptr);
  return _driverPtr->_queryCapability(cap);
}

uint32_t DriverInstance::getNumGpus() const {
  CHECK(_driverPtr != nullptr);
  return _driverPtr->_getNumGpus();
}

DeviceContextShPtr DriverInstance::createDeviceContext(
    const WindowSettings& windowSettings,
    const RendererSettings& rendererSettings) {
  CHECK(_driverPtr != nullptr);

  auto deviceContextPtr =
      _driverPtr->_createDeviceContext(windowSettings, rendererSettings);

  RUNTIME_EX_ASSERT(deviceContextPtr != nullptr, "Failed to create DeviceContext");

  deviceContextPtr->_setShaderBuilder(_shaderBuilder);
  deviceContextPtr->_createResourceManager(deviceContextPtr);

  return deviceContextPtr;
}

}  // namespace Rendering
