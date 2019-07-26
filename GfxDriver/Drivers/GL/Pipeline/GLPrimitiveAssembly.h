#ifndef GFXDRIVER_DRIVERS_GL_PIPELINE_GLPRIMITIVEASSEMBLY_H_
#define GFXDRIVER_DRIVERS_GL_PIPELINE_GLPRIMITIVEASSEMBLY_H_

#include <GfxDriver/Pipeline/PrimitiveAssembly.h>

namespace GfxDriver {
namespace GL {

class GLPrimitiveAssembly : public PrimitiveAssembly {
 public:
  GLPrimitiveAssembly() = delete;
  GLPrimitiveAssembly(const DeviceContext& deviceCtx);
  ~GLPrimitiveAssembly() override;

  void initialize(const std::string& resourceTrackingString,
                  const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
                  const GLIndexBufferShPtr& iboPtr = nullptr) final;

  void initialize(const std::string& resourceTrackingString,
                  const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                  const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                  const uint32_t numInstancesPerAttr = 1,
                  const GLIndexBufferShPtr& instancedIboPtr = nullptr) final;

  uint32_t numVertices() const final;
  uint32_t numIndices() const final;
  uint32_t numInstances() const final;
  bool isDirty() const final;

  void bindGLVertexArray() final;

 protected:
  void shutdown();

 private:
  const DeviceContext& _deviceCtx;
  GLVertexArray* _vertexArray;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_DRIVERS_GL_PIPELINE_GLPRIMITIVEASSEMBLY_H_
