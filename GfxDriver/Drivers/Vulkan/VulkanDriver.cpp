#include "GfxDriver/Drivers/Vulkan/VulkanDriver.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/Instance.h"
#include "GfxDriver/Drivers/Vulkan/Platform.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/RenderError.h"

// @TODO(se) @TODO(scb) remove once concrete VulkanResourceManager exists
#include "GfxDriver/Resources/ResourceManager.h"

namespace GfxDriver {
namespace Vulkan {

VulkanDriver::VulkanDriver() {
  platform_ = std::make_unique<Platform>();
  CHECK(platform_);

  instance_ = platform_->createInstance();

  shader_preamble_str_ =
      "#version 450\n#extension GL_ARB_separate_shader_objects : enable\n";
}

VulkanDriver::~VulkanDriver() {
  platform_->destroyInstance(std::move(instance_));
  platform_ = nullptr;
}

uint32_t VulkanDriver::getNumGpus() const {
  return instance_->getNumGpus();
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

// stub
// @TODO(se) @TODO(scb) do it proper, like!
class VulkanResourceManagerStub : public ResourceManager {
 public:
  explicit VulkanResourceManagerStub(const DeviceContext& device_ctx,
                                     const ShaderManager& shader_mgr)
      : ResourceManager(device_ctx, shader_mgr) {}
  ~VulkanResourceManagerStub() = default;
  VulkanResourceManagerStub() = delete;

  Shader* createShader(const std::string& resource_tracking_string,
                       ShaderManager::BuilderShPtrVector& builders) final {
    return nullptr;
  }

  Shader* cloneShaderFrom(const Shader* src_shader) final { return nullptr; }

  Texture2d* createTexture2d(const std::string& resource_tracking_string,
                             uint32_t width,
                             uint32_t height,
                             PixelFormat pixel_format,
                             uint32_t num_samples = 1,
                             TextureSamplerState sampler_state = TextureSamplerState(),
                             const void* pixel_data = nullptr) final {
    return nullptr;
  }

  Texture2dArray* createTexture2dArray(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState()) final {
    return nullptr;
  }

  Framebuffer* createFramebuffer(const std::string& resource_tracking_string,
                                 AttachmentManager& attachment_mgr) final {
    return nullptr;
  }

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      GL::GLIndexBuffer::IndexType index_type =
          GL::GLIndexBuffer::IndexType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      GL::GLIndexBuffer::IndexType index_type =
          GL::GLIndexBuffer::IndexType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<uint16_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<uint32_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<GL::IndirectDrawVertexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<GL::IndirectDrawIndexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createVertexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createVertexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createPixelBuffer(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createPixelBuffer(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      void* pixel_data,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createUniformBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createUniformBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createShaderStorageBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createShaderStorageBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  void destroyShader(Shader* shader) final {}
  void destroyTexture2d(Texture2d* tex) final {}
  void destroyTexture2dArray(Texture2dArray* tex_array) final {}
  void destroyFramebuffer(Framebuffer* framebuffer) final {}
  void destroyUniformBuffer(Buffer* buffer) final {}
  void destroyShaderStorageBuffer(Buffer* buffer) final {}
  void destroyVertexBuffer(Buffer* buffer) final {}
  void destroyIndexBuffer(Buffer* buffer) final {}
  void destroyIndirectDrawVertexBuffer(Buffer* buffer) final {}
  void destroyIndirectDrawIndexBuffer(Buffer* buffer) final {}
  void destroyPixelBuffer(Buffer* buffer) final {}

  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      Buffer* ibo = nullptr) const final {
    return nullptr;
  }
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      Buffer* instanced_ibo = nullptr) const final {
    return nullptr;
  }

  MaterialUqPtr createMaterial(const std::string& resource_tracking_string,
                               ShaderManager::BuilderShPtrVector& builders) const {
    return nullptr;
  }
  MaterialUqPtr cloneMaterial(const Material& material_to_clone) const final {
    return nullptr;
  };
};

// TODO(scb): temporary stub implementation of DeviceContext, required
// for createDeviceContext() (unique_ptr needs a complete type).
class VulkanDeviceContextStub : public DeviceContext {
 public:
  explicit VulkanDeviceContextStub(const BaseDriver& driver, const DeviceId gpu_id)
      : DeviceContext(driver) {}
  ~VulkanDeviceContextStub() override {}

  const DeviceId getGpuId() const final { return 0; }
  const omnisci::UUID& getGpuUUID() const final { return omnisci::empty_uuid; }

  void setClearColor(const std::array<float, 4>& color) const final {}
  void setClearColor(const float r,
                     const float g,
                     const float b,
                     const float a) const final {}
  void setClearDepth(const float depth) const final {}

  void clearColor() const final {}
  void clearDepth() const final {}
  void clearAll() const final {}

  ResourceManager& getResourceManager() const final { return *resource_manager_; }

  Objects::Viewport getViewport() const final { return Objects::Viewport(); }

 protected:
  void makeActiveOnCurrentThreadImpl() final {}
  void makeInactiveImpl() final {}

 private:
  void createResourceManager(const ShaderManager& shader_mgr) final {
    resource_manager_ = std::make_unique<VulkanResourceManagerStub>(*this, shader_mgr);
  }

  ResourceManagerUqPtr resource_manager_;
};

// From BaseDriver
DeviceContextUqPtr VulkanDriver::createDeviceContextInternal(
    const omnisci::UUID& uuid,
    const DeviceId gpu_id,
    const BaseDriver& driver,
    const ShaderManager& shader_mgr) {
  return std::make_unique<VulkanDeviceContextStub>(driver, gpu_id);
}

std::string VulkanDriver::getShaderTypeDefinesMacro() const {
  return std::string();
}

std::string VulkanDriver::getShaderExtensionStr() const {
  return shader_preamble_str_;
}

// VulkanDriver
void VulkanDriver::initializePlatform() {}

}  // namespace Vulkan
}  // namespace GfxDriver
