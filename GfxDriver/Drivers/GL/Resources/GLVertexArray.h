#pragma once

#include <map>
#include <string>

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"

// for constructor parameter types
// those should be moved into GfxDriver/Types.h
// but not yet because they still depend on GL
// @TODO(se) tidy this up
#include "GfxDriver/Pipeline/PrimitiveAssembly.h"

namespace GfxDriver {
namespace GL {

class GLVertexArray : public Resource {
 public:
  explicit GLVertexArray(const DeviceContext& device_ctx);
  explicit GLVertexArray(
      const DeviceContext& device_ctx,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      GLIndexBuffer* ibo = nullptr);
  explicit GLVertexArray(const DeviceContext& device_ctx,
                         const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
                         const VboLayoutAttrToShaderAttrMap& instances_attr_map,
                         const uint32_t num_instances_per_attr = 1,
                         GLIndexBuffer* instanced_ibo = nullptr);
  ~GLVertexArray() override;

  uint32_t numVertices() const { return num_vertices_cache_.count; }
  uint32_t numIndices() const;
  uint32_t numInstances() const { return num_instances_cache_.count; }

  bool isInstanced() const { return num_instances_cache_.count > 0; }

  ResourceHandle getResourceHandle() const final { return vao_; }

  void validateBuffers();

  bool usesVbo(const GLVertexBuffer* vbo, const GLBufferLayoutShPtr& layout) const;
  bool usesIbo(const GLIndexBuffer* ibo) const;
  GLVertexBuffer* getLastBoundVbo() const {
    return reinterpret_cast<GLVertexBuffer*>(bound_vbo_.first);
  }
  GLIndexBuffer* getLastBoundIbo() const { return bound_ibo_; }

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
             GLVertexBuffer* vbo,
             const GLBufferLayoutShPtr& layout) {
      count = new_count;
      vbo_and_layout.first = reinterpret_cast<Buffer*>(vbo);
      vbo_and_layout.second = layout;
    }

    void setLayout(const GLBufferLayoutShPtr& layout) { vbo_and_layout.second = layout; }

    bool isEmpty() const { return count == 0; }

    bool equals(GLVertexBuffer* vbo, const GLBufferLayoutShPtr& layout) {
      return (reinterpret_cast<GLVertexBuffer*>(vbo_and_layout.first) == vbo &&
              vbo_and_layout.second == layout);
    }
  };

  VboLayoutExtremaCache num_vertices_cache_;
  VboLayoutExtremaCache num_instances_cache_;

  VboAndLayoutPair bound_vbo_;
  GLIndexBuffer* bound_ibo_;

  void initResource();
  void cleanupResourceBase() final;
  void makeEmpty() final;
  void clearCaches();

  void setVboLayoutAttrs(const Shader& shader,
                         const VboAndLayoutPair& vbo_layout,
                         const VboAttrToShaderAttrList& attr_pairs,
                         const uint32_t num_instances_per_attr = 0);

  std::tuple<const Shader*, gl::GLint, gl::GLint, gl::GLint> preInitialize();
  void postInitialize(GLIndexBuffer* ibo,
                      gl::GLint curr_vao,
                      gl::GLint curr_vbo,
                      gl::GLint curr_ibo);

  void initialize(const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
                  GLIndexBuffer* ibo);
  void initialize(const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
                  const VboLayoutAttrToShaderAttrMap& instances_attr_map,
                  const uint32_t num_instances_per_attr,
                  GLIndexBuffer* instanced_ibo);

  void addVertexBuffer(GLVertexBuffer* vbo,
                       const GLBufferLayoutShPtr& layout,
                       const bool is_instances_buffer);
  void removeAllBufferRsrcs();
  void syncWithVBOs();

  struct VboPtrs {
    GLVertexBuffer* vbo = nullptr;
    std::map<GLBufferLayoutShPtr, std::pair<uint32_t, uint32_t>> layouts;
    bool is_instances_vbo;
  };

  std::map<const GLVertexBuffer*, VboPtrs> used_vbos_;

  friend class ::GfxDriver::GL::GLVertexBuffer;
  friend class ::GfxDriver::GL::GLIndexBuffer;
};

}  // namespace GL
}  // namespace GfxDriver
