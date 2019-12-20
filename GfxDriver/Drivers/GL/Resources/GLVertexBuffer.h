#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLLayoutBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"
#include "GfxDriver/Resources/BufferLayout.h"

namespace GfxDriver {
namespace GL {

class GLVertexBuffer : public PrimitiveAssemblyDependency, public GLLayoutBuffer {
 public:
  explicit GLVertexBuffer(const DeviceContext& deviceCtx,
                          BufferAccessType accessType = BufferAccessType::kHostVisible,
                          BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  explicit GLVertexBuffer(const DeviceContext& deviceCtx,
                          uint64_t numBytes,
                          BufferAccessType accessType = BufferAccessType::kHostVisible,
                          BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  ~GLVertexBuffer() override;

  uint32_t numVertices(const BufferLayoutShPtr& layoutPtr = nullptr) const;

  void create(const void* data,
              const uint64_t numBytes,
              const BufferLayoutShPtr& layoutPtr) final;
  void updateSubData(const void* data,
                     const uint64_t numBytes,
                     const uint64_t offsetBytes,
                     const BufferLayoutShPtr& layoutPtr) final;

 private:
  void makeEmpty() final;

  void bindToShaderInternal(const Shader& activeShader,
                            const BufferLayoutShPtr& layoutPtr = nullptr,
                            const std::string& attr = "",
                            const std::string& shaderAttr = "",
                            const uint32_t numInstancesPerAttr = 0);

  void markDirty() final { markPrimitiveAssembliesDirty(); }

  friend class ::GfxDriver::GL::GLVertexArray;
};

}  // namespace GL
}  // namespace GfxDriver
