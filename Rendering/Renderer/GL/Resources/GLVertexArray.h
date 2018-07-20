#ifndef RENDERING_GL_RESOURCES_GLVERTEXARRAY_H_
#define RENDERING_GL_RESOURCES_GLVERTEXARRAY_H_

#include <map>
#include <set>
#include <string>
#include <vector>
#include "GLResource.h"
#include "Types.h"

namespace Rendering {
namespace GL {
namespace Resources {

typedef std::pair<std::string, std::string> VboAttrToShaderAttrPair;
typedef std::vector<VboAttrToShaderAttrPair> VboAttrToShaderAttrList;
typedef std::map<GLVertexBufferShPtr, VboAttrToShaderAttrList> VboAttrToShaderAttrMap;
typedef std::pair<GLVertexBufferShPtr, GLBufferLayoutShPtr> VboAndLayoutPair;
typedef std::pair<GLVertexBufferWkPtr, GLBufferLayoutWkPtr> VboAndLayoutWkPair;
typedef std::map<VboAndLayoutPair, VboAttrToShaderAttrList> VboLayoutAttrToShaderAttrMap;

class GLVertexArray : public GLResource {
 public:
  ~GLVertexArray();

  size_t numVertices() const { return _numVerticesCache.count; }
  size_t numIndices() const;
  size_t numInstances() const { return _numInstancesCache.count; }

  bool isInstanced() const { return _numInstancesCache.count > 0; }

  gl::GLuint getId() const final { return _vao; }
  gl::GLenum getTarget() const final { return gl::GL_VERTEX_ARRAY; }

  void initialize(const VboAttrToShaderAttrMap& vboAttrToShaderAttrMap,
                  const GLIndexBufferShPtr& iboPtr = nullptr,
                  GLRenderer* renderer = nullptr);

  void initialize(const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
                  const GLIndexBufferShPtr& iboPtr = nullptr,
                  GLRenderer* renderer = nullptr);

  void initialize(const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                  const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                  const size_t numInstancesPerAttr = 1,
                  const GLIndexBufferShPtr& instancedIboPtr = nullptr,
                  GLRenderer* renderer = nullptr);

  void validateBuffers();

  bool usesVbo(const GLVertexBufferShPtr& vbo, const GLBufferLayoutShPtr& layout) const;
  bool usesVbo(const GLVertexBuffer* vbo, const GLBufferLayoutShPtr& layout) const;
  bool hasVboReference(const GLVertexBufferShPtr& vbo) const;
  bool hasVboReference(const GLVertexBuffer* vbo) const;
  bool usesIbo(const GLIndexBufferShPtr& ibo) const;
  bool usesIbo(const GLIndexBuffer* ibo) const;
  bool hasIboReference(const GLIndexBufferShPtr& ibo) const;
  bool hasIboReference(const GLIndexBuffer* ibo) const;
  GLVertexBufferShPtr getLastBoundVbo() const { return _boundVboPtr.first.lock(); }
  GLIndexBufferShPtr getLastBoundIbo() const { return _boundIboPtr.getSharedPtr(); }

  bool isDirty() const { return _dirty; }

 private:
  explicit GLVertexArray(const RendererWkPtr& rendererPtr);

  explicit GLVertexArray(const RendererWkPtr& rendererPtr,
                         const VboAttrToShaderAttrMap& vboAttrToShaderAttrMap,
                         const GLIndexBufferShPtr& iboPtr = nullptr);

  explicit GLVertexArray(const RendererWkPtr& rendererPtr,
                         const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
                         const GLIndexBufferShPtr& iboPtr = nullptr);

  explicit GLVertexArray(const RendererWkPtr& rendererPtr,
                         const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                         const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                         const size_t numInstancesPerAttr = 1,
                         const GLIndexBufferShPtr& instancedIboPtr = nullptr);

  gl::GLuint _vao;

  bool _dirty;

  struct VboLayoutExtremaCache {
    size_t count;
    VboAndLayoutWkPair vboAndLayout;

    VboLayoutExtremaCache() : count(0) {}

    void clear() {
      count = 0;
      vboAndLayout.first.reset();
      vboAndLayout.second.reset();
    }

    void set(const size_t newCount,
             const GLVertexBufferShPtr& vbo,
             const GLBufferLayoutShPtr& layout) {
      count = newCount;
      vboAndLayout.first = vbo;
      vboAndLayout.second = layout;
    }

    void setLayout(const GLBufferLayoutShPtr& layout) { vboAndLayout.second = layout; }

    bool isEmpty() const { return count == 0; }

    bool equals(const GLVertexBufferShPtr& vbo, const GLBufferLayoutShPtr& layout) const {
      return (vboAndLayout.first.lock() == vbo && vboAndLayout.second.lock() == layout);
    }
  };

  VboLayoutExtremaCache _numVerticesCache;
  VboLayoutExtremaCache _numInstancesCache;

  VboAndLayoutWkPair _boundVboPtr;

  struct IboPtrs {
    GLIndexBuffer const* ibo_real_ptr;
    GLIndexBufferWkPtr ibo_wk_ptr;

    IboPtrs() : ibo_real_ptr(nullptr) {}

    void set(const GLIndexBufferShPtr& ibo) {
      ibo_wk_ptr = ibo;
      ibo_real_ptr = ibo.get();
    }

    void reset() {
      ibo_real_ptr = nullptr;
      ibo_wk_ptr.reset();
    }
    GLIndexBufferShPtr getSharedPtr() const { return ibo_wk_ptr.lock(); }
  };
  IboPtrs _boundIboPtr;

  void _initResource();
  void _cleanupResource() final;
  void _makeEmpty() final;
  void _clearCaches();

  void _setVboLayoutAttrs(GLShader* shader,
                          const VboAndLayoutPair& vboLayout,
                          const VboAttrToShaderAttrList& attrPairs,
                          const size_t numInstancesPerAttr = 0);

  std::tuple<GLShaderShPtr, gl::GLint, gl::GLint, gl::GLint> _preInitialize(
      GLRenderer* renderer);
  void _postInitialize(const GLIndexBufferShPtr& iboPtr,
                       gl::GLint currVao,
                       gl::GLint currVbo,
                       gl::GLint currIbo);
  void _initialize(const VboAttrToShaderAttrMap& vboAttrToShaderAttrMap,
                   const GLIndexBufferShPtr& iboPtr,
                   GLRenderer* renderer);

  void _initialize(const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
                   const GLIndexBufferShPtr& iboPtr,
                   GLRenderer* renderer);

  void _initialize(const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                   const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                   const size_t numInstancesPerAttr,
                   const GLIndexBufferShPtr& instancedIboPtr,
                   GLRenderer* renderer);

  void _setDirtyFlag(const bool dirtyFlag) { _dirty = dirtyFlag; }
  void _addVertexBuffer(const GLVertexBufferShPtr& vbo,
                        const GLBufferLayoutShPtr& layout,
                        const bool isInstancesBuffer);
  void _deleteAllBufferRsrcs();
  void _syncWithVBOs();

  struct VboPtrs {
    GLVertexBufferWkPtr vboPtr;
    std::map<GLBufferLayoutShPtr, std::pair<size_t, size_t>> layouts;
    bool isInstancesVbo;
  };

  std::map<const GLVertexBuffer*, VboPtrs> _usedVbos;

  friend class ::Rendering::GL::GLResourceManager;
  friend class ::Rendering::GL::Resources::GLVertexBuffer;
  friend class ::Rendering::GL::Resources::GLIndexBuffer;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLVERTEXARRAY_H_
