#ifndef GFXDRIVER_RESOURCEMANAGER_H_
#define GFXDRIVER_RESOURCEMANAGER_H_

// @TODO(se) remove GL resource includes as each gets abstracted
#include <GfxDriver/Drivers/GL/Resources/GLIndexBuffer.h>
#include <GfxDriver/Drivers/GL/Resources/GLIndirectDrawBuffer.h>
#include <GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h>
#include <GfxDriver/Drivers/GL/Resources/GLShader.h>
#include <GfxDriver/Drivers/GL/Resources/GLShaderStorageBuffer.h>
#include <GfxDriver/Drivers/GL/Resources/GLUniformBuffer.h>
#include <GfxDriver/Drivers/GL/Resources/GLVertexArray.h>
#include <GfxDriver/Drivers/GL/Resources/GLVertexBuffer.h>
#include <GfxDriver/Drivers/GL/Resources/Types.h>

// retain these full resource includes for those with child classes
#include <GfxDriver/Resources/Framebuffer.h>

#include <GfxDriver/Types.h>

#include <GfxDriver/ShaderCompiler/ShaderManager.h>
#include <GfxDriver/ShaderCompiler/Types.h>

#include <string>
#include <vector>

namespace GfxDriver {

class ResourceManager {
 public:
  explicit ResourceManager(const DeviceContext& deviceCtx, const ShaderManager& shaderMgr)
      : _deviceCtx(deviceCtx), _shaderMgr(shaderMgr) {}
  virtual ~ResourceManager() = default;

  ResourceManager() = delete;

  const ShaderManager& getShaderManager() const { return _shaderMgr; }

  // TODO(scb): Due to the way SymbolMark manages its shaders, GLShader MUST
  // be a shared_ptr for now.
  virtual GL::GLShaderShPtr createShader(ShaderManager::BuilderShPtrVector& builders) = 0;

  virtual GL::GLShaderShPtr cloneShader(GL::GLShader& src,
                                        const DeviceContext& targetDevice) = 0;

  virtual Texture2d* createTexture2d(
      const std::string& resourceTrackingString,
      uint32_t width,
      uint32_t height,
      PixelFormat pixelFormat,
      uint32_t numSamples = 1,
      TextureSamplerState samplerState = TextureSamplerState(),
      const void* pixelData = nullptr) = 0;

  virtual Texture2dArray* createTexture2dArray(
      const std::string& resourceTrackingString,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixelFormat,
      uint32_t numSamples = 1,
      TextureSamplerState samplerState = TextureSamplerState()) = 0;

  virtual Framebuffer* createFramebuffer(const std::string& resourceTrackingString,
                                         AttachmentManager& attachmentMgr) = 0;

  virtual GL::GLIndexBufferShPtr createIndexBuffer(
      GL::GLIndexBuffer::IndexType indexType = GL::GLIndexBuffer::IndexType::UNSIGNED_INT,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLIndexBufferShPtr createIndexBuffer(
      uint64_t numBytes,
      GL::GLIndexBuffer::IndexType indexType = GL::GLIndexBuffer::IndexType::UNSIGNED_INT,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint16_t>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint32_t>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      const std::vector<GL::IndirectDrawVertexData>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      const std::vector<GL::IndirectDrawIndexData>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLVertexBufferShPtr createVertexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLVertexBufferShPtr createVertexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) = 0;

  virtual GL::GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      PixelFormat pixelFormat,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) = 0;

  virtual GL::GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      PixelFormat pixelFormat,
      void* pixelData,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) = 0;

  virtual GL::GLUniformBufferShPtr createUniformBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) = 0;

  virtual GL::GLUniformBufferShPtr createUniformBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) = 0;

  virtual GL::GLShaderStorageBufferShPtr createShaderStorageBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) = 0;

  virtual GL::GLShaderStorageBufferShPtr createShaderStorageBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) = 0;

  virtual GL::GLVertexArrayShPtr createVertexArray() = 0;

  virtual GL::GLVertexArrayShPtr createVertexArray(
      const GL::VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
      const GL::GLIndexBufferShPtr& iboPtr = nullptr) = 0;

  virtual GL::GLVertexArrayShPtr createInstancingVertexArray(
      const GL::VboLayoutAttrToShaderAttrMap& instancedAttrMap,
      const GL::VboLayoutAttrToShaderAttrMap& instancesAttrMap,
      const uint32_t numInstancesPerAttr = 1,
      const GL::GLIndexBufferShPtr& instancedIboPtr = nullptr) = 0;

  virtual void destroyTexture2d(Texture2d* texPtr) = 0;
  virtual void destroyTexture2dArray(Texture2dArray* texArrayPtr) = 0;
  virtual void destroyFramebuffer(Framebuffer* framebufferPtr) = 0;

 protected:
  const DeviceContext& _deviceCtx;
  const ShaderManager& _shaderMgr;
};

}  // namespace GfxDriver

#endif  // GFXDRIVER_RESOURCEMANAGER_H_
