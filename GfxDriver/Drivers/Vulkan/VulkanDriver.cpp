#include "../../DeviceContext.h"

#include "Instance.h"
#include "Platform.h"
#include "VulkanDriver.h"

#include "../../RenderError.h"

// @TODO(se) @TODO(scb) remove once concrete VulkanResourceManager exists
#include <GfxDriver/Resources/ResourceManager.h>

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
  explicit VulkanResourceManagerStub(const DeviceContext& deviceCtx,
                                     const ShaderManager& shaderMgr)
      : ResourceManager(deviceCtx, shaderMgr) {}
  ~VulkanResourceManagerStub() = default;
  VulkanResourceManagerStub() = delete;

  // TODO(scb): Due to the way SymbolMark manages its shaders, GLShader MUST
  // be a shared_ptr for now.
  GL::GLShaderShPtr createShader(const std::string& resourceTrackingString,
                                 ShaderManager::BuilderShPtrVector& builders) final {
    return nullptr;
  }

  GL::GLShaderShPtr cloneShader(GL::GLShader& src,
                                const DeviceContext& targetDevice) final {
    return nullptr;
  }

  Texture2d* createTexture2d(const std::string& resourceTrackingString,
                             uint32_t width,
                             uint32_t height,
                             PixelFormat pixelFormat,
                             uint32_t numSamples = 1,
                             TextureSamplerState samplerState = TextureSamplerState(),
                             const void* pixelData = nullptr) final {
    return nullptr;
  }

  Texture2dArray* createTexture2dArray(
      const std::string& resourceTrackingString,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixelFormat,
      uint32_t numSamples = 1,
      TextureSamplerState samplerState = TextureSamplerState()) final {
    return nullptr;
  }

  Framebuffer* createFramebuffer(const std::string& resourceTrackingString,
                                 AttachmentManager& attachmentMgr) final {
    return nullptr;
  }

  GL::GLIndexBufferShPtr createIndexBuffer(
      GL::GLIndexBuffer::IndexType indexType = GL::GLIndexBuffer::IndexType::UNSIGNED_INT,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLIndexBufferShPtr createIndexBuffer(
      uint64_t numBytes,
      GL::GLIndexBuffer::IndexType indexType = GL::GLIndexBuffer::IndexType::UNSIGNED_INT,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint16_t>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint32_t>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      const std::vector<GL::IndirectDrawVertexData>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      const std::vector<GL::IndirectDrawIndexData>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLVertexBufferShPtr createVertexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLVertexBufferShPtr createVertexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  GL::GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      PixelFormat pixelFormat,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  GL::GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      PixelFormat pixelFormat,
      void* pixelData,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  GL::GLUniformBufferShPtr createUniformBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  GL::GLUniformBufferShPtr createUniformBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  GL::GLShaderStorageBufferShPtr createShaderStorageBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  GL::GLShaderStorageBufferShPtr createShaderStorageBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  void destroyTexture2d(Texture2d* texPtr) final {}
  void destroyTexture2dArray(Texture2dArray* texArrayPtr) final {}
  void destroyFramebuffer(Framebuffer* framebufferPtr) final {}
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

  PrimitiveAssemblyUqPtr createPrimitiveAssembly() const final { return nullptr; }

 protected:
  void _makeActiveOnCurrentThreadImpl() final {}
  void _makeInactiveImpl() final {}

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
