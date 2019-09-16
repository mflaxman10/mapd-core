#include "GfxDriver/Drivers/Vulkan/VulkanDriver.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/Instance.h"
#include "GfxDriver/Drivers/Vulkan/Platform.h"
#include "GfxDriver/RenderError.h"

// @TODO(se) @TODO(scb) remove once concrete VulkanResourceManager exists
#include "GfxDriver/Resources/ResourceManager.h"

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
    case DriverCapability::kNoError:
    case DriverCapability::kSpirV:
    case DriverCapability::kPipelineStats:
    case DriverCapability::kExternalMemoryObject:
    case DriverCapability::kExternalSemaphore:
      return true;
    case DriverCapability::kShaderAtomicCounter:
      return false;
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

  const ShaderManager& getShaderManager() const final { return shader_mgr_; }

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

  Buffer* createReadPixelBuffer2d(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createReadPixelBuffer2d(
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

  void destroyShader(Shader* shader_ptr) final {}
  void destroyTexture2d(Texture2d* tex_ptr) final {}
  void destroyTexture2dArray(Texture2dArray* tex_array_ptr) final {}
  void destroyFramebuffer(Framebuffer* framebuffer_tr) final {}
  void destroyUniformBuffer(Buffer* buffer_ptr) final {}
  void destroyShaderStorageBuffer(Buffer* buffer_ptr) final {}
  void destroyVertexBuffer(Buffer* buffer_ptr) final {}
  void destroyIndexBuffer(Buffer* buffer_ptr) final {}
  void destroyIndirectDrawVertexBuffer(Buffer* buffer_ptr) final {}
  void destroyIndirectDrawIndexBuffer(Buffer* buffer_ptr) final {}
  void destroyPixelBuffer(Buffer* buffer_ptr) final {}

  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      Buffer* ibo_ptr = nullptr) const final {
    return nullptr;
  }
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      Buffer* instanced_ibo_ptr = nullptr) const final {
    return nullptr;
  }
  MaterialUqPtr createMaterial() const final { return nullptr; }
  MaterialUqPtr cloneMaterial(const Material& material_to_clone) const final {
    return nullptr;
  };
};

// TODO(scb): temporary stub implementation of DeviceContext, required
// for _createDeviceContext() (unique_ptr needs a complete type).
class VulkanDeviceContextStub : public DeviceContext {
 public:
  explicit VulkanDeviceContextStub(const BaseDriver& driver,
                                   const RendererSettings& settings)
      : DeviceContext(driver, settings) {}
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

  ResourceManager& getResourceManager() const final { return *_resourceMgr; }

 protected:
  void makeActiveOnCurrentThreadImpl() final {}
  void makeInactiveImpl() final {}

 private:
  void _createResourceManager(const ShaderManager& shaderMgr) final {
    _resourceMgr = std::make_unique<VulkanResourceManagerStub>(*this, shaderMgr);
  }

  ResourceManagerUqPtr _resourceMgr;
};

// From BaseDriver
DeviceContextUqPtr VulkanDriver::_createDeviceContext(
    const BaseDriver& driver,
    const Settings::WindowSettings& windowSettings,
    const Settings::RendererSettings& rendererSettings) {
  return std::make_unique<VulkanDeviceContextStub>(driver, rendererSettings);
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
