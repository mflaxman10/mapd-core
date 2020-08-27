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

DriverInstance::DriverInstance(DriverType type, const GfxContext& gfx_context)
    : driver_{nullptr}, driver_type_{type}, gfx_context_{gfx_context} {
  if (std::this_thread::get_id() != main_thread_id_) {
    THROW_RUNTIME_EX("A GLDevice instance can only be created on the main thread");
  }

  switch (type) {
    case DriverType::kOpenGL:
#ifdef OMNISCI_GL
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

  auto uuids = driver_->getUUIDs();
  for (int32_t i = 0; i < static_cast<int32_t>(uuids.size()); ++i) {
    device_group_.push_back({i, i, uuids[i]});
  }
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

DriverType DriverInstance::getType() const {
  return driver_type_;
}

uint32_t DriverInstance::getNumGpus() const {
  CHECK(driver_ != nullptr);
  return driver_->getNumGpus();
}

const omnisci::DeviceGroup& DriverInstance::getDeviceGroup() const {
  return device_group_;
}

std::vector<omnisci::UUID> DriverInstance::getUUIDs() const {
  CHECK(driver_ != nullptr);
  return driver_->getUUIDs();
}

void DriverInstance::initShaderManager(ShaderManager& shader_mgr) const {
  bool use_vulkan_rules = driver_type_ == DriverType::kVulkan;
  shader_mgr.init(driver_->getShaderExtensionStr(), use_vulkan_rules);
}

DeviceContextUqPtr DriverInstance::createDeviceContext(const omnisci::UUID& uuid,
                                                       const DeviceId gpu_id) const {
  CHECK(driver_ != nullptr);

  auto device_context = driver_->createDeviceContextInternal(uuid, gpu_id, *driver_);

  RUNTIME_EX_ASSERT(device_context != nullptr,
                    "Failed to create DeviceContext for gpu " + std::to_string(gpu_id) +
                        ": " + to_string(uuid));

  device_context->createResourceManager(gfx_context_.getShaderManager());
  device_context->createCommandList();

  return device_context;
}

}  // namespace gfx
