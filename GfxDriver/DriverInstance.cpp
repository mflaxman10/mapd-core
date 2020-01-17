#include "GfxDriver/DriverInstance.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/RenderError.h"
#include "ShaderCompiler/ShaderManager.h"

#ifdef MAPDGL
#include "GfxDriver/Drivers/GL/OpenGLDriver.h"
#endif

#ifdef HAVE_VULKAN
#include "GfxDriver/Drivers/Vulkan/VulkanDriver.h"
#endif

namespace GfxDriver {

// store the main thread id for comparison as GLDevices
// must be created on the main thread
const std::thread::id DriverInstance::main_thread_id_ = std::this_thread::get_id();

DriverInstance::DriverInstance(DriverType type) : driver_(nullptr) {
  if (std::this_thread::get_id() != main_thread_id_) {
    THROW_RUNTIME_EX("A GLDevice instance can only be created on the main thread");
  }

  switch (type) {
    case DriverType::kOpenGL:
#ifdef MAPDGL
      driver_ = std::make_unique<GL::OpenGLDriver>();
#else
      THROW_RUNTIME_EX("OpenGL is not supported in this build");
#endif
      break;

    case DriverType::kVulkan:
#ifdef HAVE_VULKAN
      driver_ = std::make_unique<VulkanDriver>();
#else
      THROW_RUNTIME_EX("Vulkan is not supported in this build");
#endif
      break;
    default:
      THROW_RUNTIME_EX("Unknown GfxDriver type " +
                       std::to_string(static_cast<int>(type)));
  }
  LOG(INFO) << "Using GfxDriver: " << driver_->getName();
}

DriverInstance::~DriverInstance() {}

bool DriverInstance::queryCapability(DriverCapability capability) const {
  CHECK(driver_ != nullptr);
  return driver_->queryCapability(capability);
}

std::string_view DriverInstance::getName() const {
  CHECK(driver_ != nullptr);
  return driver_->getName();
}

uint32_t DriverInstance::getNumGpus() const {
  CHECK(driver_ != nullptr);
  return driver_->getNumGpus();
}

std::vector<omnisci::UUID> DriverInstance::getUUIDs() const {
  CHECK(driver_ != nullptr);
  return driver_->getUUIDs();
}

void DriverInstance::initShaderManager(ShaderManager& shader_mgr) const {
  shader_mgr.init(driver_->getShaderTypeDefinesMacro(), driver_->getShaderExtensionStr());
}

DeviceContextUqPtr DriverInstance::createDeviceContext(const omnisci::UUID& uuid,
                                                       const DeviceId gpu_id,
                                                       const ShaderManager& shader_mgr) {
  CHECK(driver_ != nullptr);

  auto device_context =
      driver_->createDeviceContextInternal(uuid, gpu_id, *driver_, shader_mgr);

  RUNTIME_EX_ASSERT(device_context != nullptr,
                    "Failed to create DeviceContext for gpu " + std::to_string(gpu_id) +
                        ": " + to_string(uuid));

  device_context->createResourceManager(shader_mgr);

  return device_context;
}

}  // namespace GfxDriver
