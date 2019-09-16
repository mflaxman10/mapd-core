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
  explicit GLVertexArray(const DeviceContext& DeviceCtx);
  explicit GLVertexArray(const DeviceContext& DeviceCtx,
                         const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
                         GLIndexBuffer* iboPtr = nullptr);
  explicit GLVertexArray(const DeviceContext& DeviceCtx,
                         const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                         const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                         const uint32_t numInstancesPerAttr = 1,
                         GLIndexBuffer* instancedIboPtr = nullptr);
  ~GLVertexArray() override;

  uint32_t numVertices() const { return _numVerticesCache.count; }
  uint32_t numIndices() const;
  uint32_t numInstances() const { return _numInstancesCache.count; }

  bool isInstanced() const { return _numInstancesCache.count > 0; }

  ResourceHandle getResourceHandle() const final { return _vao; }

  void initialize(const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
                  GLIndexBuffer* iboPtr = nullptr);

  void initialize(const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                  const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                  const uint32_t numInstancesPerAttr = 1,
                  GLIndexBuffer* instancedIboPtr = nullptr);

  void validateBuffers();

  bool usesVbo(const GLVertexBuffer* vbo, const GLBufferLayoutShPtr& layout) const;
  bool usesIbo(const GLIndexBuffer* ibo) const;
  GLVertexBuffer* getLastBoundVbo() const {
    return reinterpret_cast<GLVertexBuffer*>(_boundVboPtr.first);
  }
  GLIndexBuffer* getLastBoundIbo() const { return _boundIboPtr; }

  bool isDirty() const { return _dirty; }
  void setDirtyFlag() { _dirty = true; }
  void clearDirtyFlag() { _dirty = false; }

 private:
  gl::GLuint _vao;

  bool _dirty;

  struct VboLayoutExtremaCache {
    uint32_t count;
    VboAndLayoutPair vboAndLayout;

    VboLayoutExtremaCache() : count(0) {}

    void clear() {
      count = 0;
      vboAndLayout.first = nullptr;
      vboAndLayout.second.reset();
    }

    void set(const uint32_t newCount,
             GLVertexBuffer* vbo,
             const GLBufferLayoutShPtr& layout) {
      count = newCount;
      vboAndLayout.first = reinterpret_cast<Buffer*>(vbo);
      vboAndLayout.second = layout;
    }

    void setLayout(const GLBufferLayoutShPtr& layout) { vboAndLayout.second = layout; }

    bool isEmpty() const { return count == 0; }

    bool equals(GLVertexBuffer* vbo, const GLBufferLayoutShPtr& layout) {
      return (reinterpret_cast<GLVertexBuffer*>(vboAndLayout.first) == vbo &&
              vboAndLayout.second == layout);
    }
  };

  VboLayoutExtremaCache _numVerticesCache;
  VboLayoutExtremaCache _numInstancesCache;

  VboAndLayoutPair _boundVboPtr;

  GLIndexBuffer* _boundIboPtr;

  void _initResource();
  void _cleanupResource() final;
  void _makeEmpty() final;
  void _clearCaches();

  void _setVboLayoutAttrs(const Shader& shader,
                          const VboAndLayoutPair& vboLayout,
                          const VboAttrToShaderAttrList& attrPairs,
                          const uint32_t numInstancesPerAttr = 0);

  // returns shader, currVao, currVbo, currIbo
  std::tuple<const Shader*, gl::GLint, gl::GLint, gl::GLint> _preInitialize();
  void _postInitialize(GLIndexBuffer* iboPtr,
                       gl::GLint currVao,
                       gl::GLint currVbo,
                       gl::GLint currIbo);

  void _initialize(const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
                   GLIndexBuffer* iboPtr);

  void _initialize(const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                   const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                   const uint32_t numInstancesPerAttr,
                   GLIndexBuffer* instancedIboPtr);

  void _addVertexBuffer(GLVertexBuffer* vbo,
                        const GLBufferLayoutShPtr& layout,
                        const bool isInstancesBuffer);
  void _removeAllBufferRsrcs();
  void _syncWithVBOs();

  struct VboPtrs {
    GLVertexBuffer* vboPtr = nullptr;
    std::map<GLBufferLayoutShPtr, std::pair<uint32_t, uint32_t>> layouts;
    bool isInstancesVbo;
  };

  std::map<const GLVertexBuffer*, VboPtrs> _usedVbos;

  friend class ::GfxDriver::GL::GLVertexBuffer;
  friend class ::GfxDriver::GL::GLIndexBuffer;
};

}  // namespace GL
}  // namespace GfxDriver
