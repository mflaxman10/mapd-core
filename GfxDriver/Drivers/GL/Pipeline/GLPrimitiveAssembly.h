#pragma once

#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Pipeline/PrimitiveAssembly.h"
#include "GfxDriver/Resources/ResourcePtr.h"

namespace gfx {
namespace GL {

gl::GLenum primitive_topology_to_gl_enum(PrimitiveTopology topology);

class GLPrimitiveAssembly : public PrimitiveAssembly {
 public:
  explicit GLPrimitiveAssembly(
      const DeviceContext& device_ctx,
      std::string_view resource_tracking_string,
      const PrimitiveTopology topology,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      const IndexBuffer* ibo);
  explicit GLPrimitiveAssembly(const DeviceContext& device_ctx,
                               std::string_view resource_tracking_string,
                               const PrimitiveTopology topology,
                               const Material& material,
                               const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
                               const VboLayoutAttrToShaderAttrMap& instances_attr_map,
                               const uint32_t num_instances_per_attr,
                               const IndexBuffer* instanced_ibo);
  GLPrimitiveAssembly() = delete;
  ~GLPrimitiveAssembly() final;

  uint32_t numVertices() const final;
  uint32_t numIndices() const final;
  uint32_t numInstances() const final;
  bool isDirty() const final;
  void markDirty() final;

  void bindGLVertexArray() const;

 protected:
  void shutdown();

 private:
  const DeviceContext& device_ctx_;
  resource_ptr<GLVertexArray> vertex_array_;
};

}  // namespace GL
}  // namespace gfx
