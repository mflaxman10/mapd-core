#include "GfxDriver/DriverInstance.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/RenderError.h"
#include "ShaderCompiler/ShaderManager.h"

#ifdef OMNISCI_GL
#include "GfxDriver/Drivers/GL/OpenGLDriver.h"
#endif

#ifdef HAVE_VULKAN
#include "GfxDriver/Drivers/Vulkan/VulkanDriver.h"
#endif

namespace gfx {

// store the main thread id for comparison as GLDevices
// must be created on the main thread
const std::thread::id DriverInstance::main_thread_id_ = std::this_thread::get_id();

DriverInstance::DriverInstance(DriverType type,
                               GfxUsage usage,
                               const GfxContext& gfx_context)
    : driver_{nullptr}, gfx_context_{gfx_context} {
  if (std::this_thread::get_id() != main_thread_id_) {
    THROW_RUNTIME_EX("A GLDevice instance can only be created on the main thread");
  }

  switch (type) {
    case DriverType::kOpenGL:
#ifdef OMNISCI_GL
      LOG(INFO) << "Using GfxDriver: OpenGL";
      driver_ = std::make_unique<GL::OpenGLDriver>();
#else
      THROW_RUNTIME_EX("OpenGL is not supported in this build");
#endif
      break;

    case DriverType::kVulkan:
#ifdef HAVE_VULKAN
      LOG(INFO) << "Using GfxDriver: Vulkan";
      driver_ = std::make_unique<VulkanDriver>(usage, gfx_context_.getCommandTimeout());
#else
      THROW_RUNTIME_EX("Vulkan is not supported in this build");
#endif
      break;
  }
  CHECK(driver_ != nullptr);

  CHECK_EQ(static_cast<int>(driver_->getDriverType()), static_cast<int>(type));

  auto uuids = driver_->getUUIDs();
  for (int32_t i = 0; i < static_cast<int32_t>(uuids.size()); ++i) {
    device_group_.push_back({i, i, uuids[i]});
  }
}

bool DriverInstance::queryCapabilities(DeviceCapabilityBits capabilities) const {
  return driver_->queryCapabilities(capabilities);
}

const DeviceLimits& DriverInstance::getLimits() const {
  return driver_->getLimits();
}

std::string_view DriverInstance::getName() const {
  return driver_->getName();
}

DriverType DriverInstance::getType() const {
  return driver_->getDriverType();
}

uint32_t DriverInstance::getNumGpus() const {
  return driver_->getNumGpus();
}

const omnisci::DeviceGroup& DriverInstance::getDeviceGroup() const {
  return device_group_;
}

std::vector<omnisci::UUID> DriverInstance::getUUIDs() const {
  return driver_->getUUIDs();
}

DeviceContextUqPtr DriverInstance::createDeviceContext(const omnisci::UUID& uuid,
                                                       const DeviceId gpu_id) const {
  auto device_context = driver_->createDeviceContextInternal(uuid, gpu_id);

  RUNTIME_EX_ASSERT(device_context != nullptr,
                    "Failed to create DeviceContext for gpu " + std::to_string(gpu_id) +
                        ": " + to_string(uuid));

  device_context->createResourceManager(gfx_context_.getShaderManager());
  device_context->createCommandList();

  return device_context;
}

}  // namespace gfx
