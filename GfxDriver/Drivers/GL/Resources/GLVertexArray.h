#pragma once

#include <map>
#include <string>

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"

#include "GfxDriver/Resources/IndexBuffer.h"

// for constructor parameter types
// those should be moved into GfxDriver/Types.h
// but not yet because they still depend on GL
// @TODO(se) tidy this up
#include "GfxDriver/Pipeline/PrimitiveAssembly.h"

namespace gfx {
namespace GL {

class GLVertexArray : public Resource {
 public:
  explicit GLVertexArray(const DeviceContext& device_ctx,
                         std::string_view resource_tracking_string);
  explicit GLVertexArray(const DeviceContext& device_ctx,
                         std::string_view resource_tracking_string,
                         const Material& material,
                         const PrimitiveAssemblyAttrInfo& attr_info,
                         const IndexBuffer* ibo = nullptr);
  explicit GLVertexArray(const DeviceContext& device_ctx,
                         std::string_view resource_tracking_string,
                         const Material& material,
                         const PrimitiveAssemblyAttrInfo& instanced_attr_info,
                         const PrimitiveAssemblyAttrInfo& instances_attr_info,
                         const uint32_t num_instances_per_attr = 1,
                         const IndexBuffer* instanced_ibo = nullptr);
  ~GLVertexArray() override;

  uint32_t numVertices() const { return num_vertices_cache_.count; }
  uint32_t numIndices() const;
  uint32_t numInstances() const { return num_instances_cache_.count; }

  bool isInstanced() const { return num_instances_cache_.count > 0; }

  ResourceHandle getResourceHandle() const final { return vao_; }

  void validateBuffers();

  bool usesVbo(const VertexBuffer* vbo, const BufferLayoutShPtr& layout) const;
  bool usesIbo(const IndexBuffer* ibo) const;
  const IndexBuffer* getLastBoundIbo() const { return bound_ibo_; }

  bool isDirty() const { return dirty_; }
  void setDirtyFlag() { dirty_ = true; }
  void clearDirtyFlag() { dirty_ = false; }

 private:
  gl::GLuint vao_;

  bool dirty_;

  struct VboLayoutExtremaCache {
    uint32_t count;
    VboAndLayoutPair vbo_and_layout;

    VboLayoutExtremaCache() : count(0) {}

    void clear() {
      count = 0;
      vbo_and_layout.first = nullptr;
      vbo_and_layout.second.reset();
    }

    void set(const uint32_t new_count,
             const VertexBuffer* vbo,
             const BufferLayoutShPtr& layout) {
      count = new_count;
      vbo_and_layout.first = vbo;
      vbo_and_layout.second = layout;
    }

    void setLayout(const BufferLayoutShPtr& layout) { vbo_and_layout.second = layout; }

    bool isEmpty() const { return count == 0; }

    bool equals(const VertexBuffer* vbo, const BufferLayoutShPtr& layout) {
      return (vbo_and_layout.first == vbo && vbo_and_layout.second == layout);
    }
  };

  VboLayoutExtremaCache num_vertices_cache_;
  VboLayoutExtremaCache num_instances_cache_;

  VboAndLayoutPair bound_vbo_;
  const IndexBuffer* bound_ibo_;

  void initResource();
  void cleanupResourceBase() final;
  void makeEmpty() final;
  void clearCaches();

  void setVboLayoutAttrs(const Material& material,
                         const PrimitiveAssemblyAttrInfo& attr_info,
                         const uint32_t num_instances_per_attr = 0);

  std::tuple<gl::GLint, gl::GLint, gl::GLint> preInitialize();
  void postInitialize(const IndexBuffer* ibo,
                      gl::GLint curr_vao,
                      gl::GLint curr_vbo,
                      gl::GLint curr_ibo);

  void addVertexBuffer(const VertexBuffer* vbo,
                       const BufferLayoutShPtr& layout,
                       const bool is_instances_buffer);
  void removeAllBufferRsrcs();
  void syncWithVBOs();

  struct VboPtrs {
    const VertexBuffer* vbo = nullptr;
    std::map<BufferLayoutShPtr, std::pair<uint32_t, uint32_t>> layouts;
    bool is_instances_vbo;
  };

  std::map<const VertexBuffer*, VboPtrs> used_vbos_;
};

}  // namespace GL
}  // namespace gfx
