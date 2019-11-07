#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLLayoutBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"
#include "GfxDriver/Resources/BufferLayout.h"

namespace GfxDriver {
namespace GL {

class GLVertexBuffer : public PrimitiveAssemblyDependency,
                       public GLLayoutBuffer<BaseBufferLayout> {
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

  void create(void* data,
              const uint64_t numBytes,
              const BufferLayoutShPtr& layoutPtr = nullptr) final;
  void updateSubData(void* data,
                     const uint64_t numBytes,
                     const uint64_t offsetBytes,
                     const BufferLayoutShPtr& layoutPtr = nullptr) final;

 private:
  void makeEmpty() final;

  void _bindToShaderInternal(const Shader& activeShader,
                             const BufferLayoutShPtr& layoutPtr = nullptr,
                             const std::string& attr = "",
                             const std::string& shaderAttr = "",
                             const uint32_t numInstancesPerAttr = 0);

  void _layoutUpdatedCB(const BoundLayoutData& preUpdateLayoutData,
                        const BoundLayoutData& postUpdateLayoutData) final {
    markPrimitiveAssembliesDirty();
  }
  void _layoutReplacedCB(const BoundLayoutData& replacedLayoutData,
                         const BoundLayoutData& replacementLayoutData) final {
    markPrimitiveAssembliesDirty();
  }
  void _layoutDeletedCB(const BoundLayoutData& layoutData) final {
    markPrimitiveAssembliesDirty();
  }
  void _allLayoutsDeletedCB() final { markPrimitiveAssembliesDirty(); }

  friend class ::GfxDriver::GL::GLVertexArray;
};

}  // namespace GL
}  // namespace GfxDriver
