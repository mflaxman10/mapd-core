#include "GLVertexArray.h"
#include "../GLRenderer.h"
#include "../GLResourceManager.h"
#include "GLIndexBuffer.h"
#include "GLVertexBuffer.h"

using namespace gl;

namespace Rendering {
namespace GL {
namespace Resources {

GLVertexArray::GLVertexArray(const RendererWkPtr& rendererPtr)
    : GLResource(rendererPtr, GLResourceType::VERTEXARRAY), _vao(0), _dirty(false) {
  _initResource();
}

GLVertexArray::GLVertexArray(const RendererWkPtr& rendererPtr,
                             const VboAttrToShaderAttrMap& vboAttrToShaderAttrMap,
                             const GLIndexBufferShPtr& iboPtr)
    : GLVertexArray(rendererPtr) {
  _initialize(vboAttrToShaderAttrMap, iboPtr, getGLRenderer());
}

GLVertexArray::GLVertexArray(
    const RendererWkPtr& rendererPtr,
    const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
    const GLIndexBufferShPtr& iboPtr)
    : GLVertexArray(rendererPtr) {
  _initialize(vboLayoutAttrToShaderAttrMap, iboPtr, getGLRenderer());
}

GLVertexArray::GLVertexArray(const RendererWkPtr& rendererPtr,
                             const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                             const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                             const size_t numInstancesPerAttr,
                             const GLIndexBufferShPtr& instancedIboPtr)
    : GLVertexArray(rendererPtr) {
  _initialize(instancedAttrMap,
              instancesAttrMap,
              numInstancesPerAttr,
              instancedIboPtr,
              getGLRenderer());
}

GLVertexArray::~GLVertexArray() {
  cleanupResource();
}

void GLVertexArray::_initResource() {
  validateRenderer(__FILE__, __LINE__);

  if (!_vao) {
    MAPD_CHECK_GL_ERROR(glGenVertexArrays(1, &_vao));
  }

  // NOTE: not setting usable yet. It should be set as usable
  // when vertex attributes are added/enabled.
}

void GLVertexArray::_cleanupResource() {
  if (_vao) {
    MAPD_CHECK_GL_ERROR(glDeleteVertexArrays(1, &_vao));
  }
  _makeEmpty();
}

void GLVertexArray::_makeEmpty() {
  _vao = 0;
  _clearCaches();
}

void GLVertexArray::_clearCaches() {
  _deleteAllBufferRsrcs();

  _numVerticesCache.clear();
  _numInstancesCache.clear();

  _boundVboPtr.first.reset();
  _boundVboPtr.second.reset();

  _boundIboPtr.reset();
}

void GLVertexArray::validateBuffers() {
  if (!_dirty) {
    return;
  }

  bool sync = false;
  std::pair<size_t, size_t> layoutData;
  GLBufferLayoutShPtr layoutToUse;
  for (auto& vboDataItem : _usedVbos) {
    std::vector<std::pair<GLBufferLayoutShPtr, GLBufferLayoutShPtr>> bufferReplacements;
    auto vbo = vboDataItem.second.vboPtr.lock();
    if (!vbo) {
      THROW_RUNTIME_EX("A vbo used by vertex array " + std::to_string(getId()) +
                       " has been removed. The vertex array is now unusable. The vertex "
                       "array will need to be re-initialized to be usable.");

      setUnusable();
      break;
    }

    for (auto& boundLayoutData : vboDataItem.second.layouts) {
      if (!vbo->hasBufferLayout(boundLayoutData.first)) {
        layoutToUse = vbo->getBufferLayoutAtOffset(boundLayoutData.second.second);
        if (!layoutToUse || *layoutToUse != *boundLayoutData.first) {
          THROW_RUNTIME_EX(
              "A buffer layout that is used by vertex array " +
              ::Rendering::GL::to_string(getRsrcId()) +
              " is no longer attached to the vertex buffer associated with it. The "
              "vertex array is now "
              "unusable. The vertex array will need to be re-initialized to be usable.");

          setUnusable();
          break;
        }
        bufferReplacements.emplace_back(
            std::make_pair(boundLayoutData.first, layoutToUse));
      } else {
        layoutToUse = boundLayoutData.first;
      }

      layoutData = vbo->getBufferLayoutData(layoutToUse);
      if (layoutData.second != boundLayoutData.second.second) {
        THROW_RUNTIME_EX(
            "A buffer layout used by vertex array " +
            ::Rendering::GL::to_string(getRsrcId()) +
            " has had its offset changed. The vertex array is now "
            "unusable. The vertex array will need to be re-initialized to be usable.");

        setUnusable();
        break;
      }

      if (layoutData.first != boundLayoutData.second.first) {
        auto numVerts = vbo->numVertices(layoutToUse);

        // TODO(croot): these lock() calls can probably be improved by instead
        // doing owner_less calls as the lock call constructs a new object
        if (vboDataItem.second.isInstancesVbo) {
          if (_numInstancesCache.equals(vbo, boundLayoutData.first)) {
            if (numVerts < _numInstancesCache.count) {
              _numInstancesCache.count = numVerts;
            } else {
              sync = true;
            }
            _numInstancesCache.setLayout(layoutToUse);
          } else if (numVerts < _numInstancesCache.count) {
            _numInstancesCache.set(numVerts, vbo, layoutToUse);
          }
        } else {
          if (_numVerticesCache.equals(vbo, boundLayoutData.first)) {
            if (numVerts < _numVerticesCache.count) {
              _numVerticesCache.count = numVerts;
            } else {
              sync = true;
            }
            _numVerticesCache.setLayout(layoutToUse);
          } else if (numVerts < _numVerticesCache.count) {
            _numVerticesCache.set(numVerts, vbo, layoutToUse);
          }
        }

        boundLayoutData.second.first = layoutData.first;
      }
    }

    for (auto replacePair : bufferReplacements) {
      auto itr = vboDataItem.second.layouts.find(replacePair.first);
      vboDataItem.second.layouts.emplace(replacePair.second, itr->second);
      vboDataItem.second.layouts.erase(itr);
    }
  }

  if (_boundIboPtr.ibo_real_ptr && _boundIboPtr.ibo_wk_ptr.expired()) {
    THROW_RUNTIME_EX("The ibo used by vertex array " + std::to_string(getId()) +
                     " has been removed. The vertex array is now unusable. The vertex "
                     "array will need to be "
                     "re-initialized to be usable.");
    setUnusable();
  }

  if (sync) {
    _syncWithVBOs();
  }

  _setDirtyFlag(false);
}

bool GLVertexArray::usesVbo(const GLVertexBufferShPtr& vbo,
                            const GLBufferLayoutShPtr& layout) const {
  if (!vbo) {
    return false;
  }

  return usesVbo(vbo.get(), layout);
}

bool GLVertexArray::usesVbo(const GLVertexBuffer* vbo,
                            const GLBufferLayoutShPtr& layout) const {
  auto itr = _usedVbos.find(vbo);
  if (itr != _usedVbos.end() && !itr->second.vboPtr.expired()) {
    if (!layout) {
      return true;
    }

    return (itr->second.layouts.find(layout) != itr->second.layouts.end());
  }
  return false;
}

bool GLVertexArray::hasVboReference(const GLVertexBufferShPtr& vbo) const {
  if (!vbo) {
    return false;
  }

  return hasVboReference(vbo.get());
}

bool GLVertexArray::hasVboReference(const GLVertexBuffer* vbo) const {
  return _usedVbos.find(vbo) != _usedVbos.end();
}

bool GLVertexArray::usesIbo(const GLIndexBufferShPtr& ibo) const {
  if (!ibo) {
    return false;
  }

  return usesIbo(ibo.get());
}

bool GLVertexArray::usesIbo(const GLIndexBuffer* ibo) const {
  if (_boundIboPtr.ibo_wk_ptr.expired()) {
    return false;
  }
  return _boundIboPtr.ibo_real_ptr == ibo;
}

bool GLVertexArray::hasIboReference(const GLIndexBufferShPtr& ibo) const {
  return hasIboReference(ibo.get());
}

bool GLVertexArray::hasIboReference(const GLIndexBuffer* ibo) const {
  if (!ibo) {
    return false;
  }
  return ibo == _boundIboPtr.ibo_real_ptr;
}

size_t GLVertexArray::numIndices() const {
  auto ibo = _boundIboPtr.getSharedPtr();
  return (ibo ? ibo->numItems() : 0);
}

void GLVertexArray::initialize(const VboAttrToShaderAttrMap& vboAttrToShaderAttrMap,
                               const GLIndexBufferShPtr& iboPtr,
                               GLRenderer* renderer) {
  GLRenderer* rendererToUse = renderer;
  GLRenderer* myRenderer = dynamic_cast<GLRenderer*>(_rendererPtr.lock().get());

  if (!rendererToUse) {
    rendererToUse = myRenderer;
  }

  CHECK(rendererToUse);

  _initialize(vboAttrToShaderAttrMap, iboPtr, rendererToUse);

  auto myRsrc = getSharedResourceFromTypePtr(this);
  CHECK(myRsrc && myRsrc.get() == this);

  for (auto& item : vboAttrToShaderAttrMap) {
    item.first->_addVertexArray(myRsrc);
  }

  if (iboPtr) {
    iboPtr->_addVertexArray(myRsrc);
  }
}

void GLVertexArray::initialize(
    const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
    const GLIndexBufferShPtr& iboPtr,
    GLRenderer* renderer) {
  GLRenderer* rendererToUse = renderer;
  GLRenderer* myRenderer = dynamic_cast<GLRenderer*>(_rendererPtr.lock().get());

  if (!rendererToUse) {
    rendererToUse = myRenderer;
  }

  CHECK(rendererToUse);

  _initialize(vboLayoutAttrToShaderAttrMap, iboPtr, rendererToUse);

  auto myRsrc = getSharedResourceFromTypePtr(this);
  CHECK(myRsrc && myRsrc.get() == this);

  for (auto& item : vboLayoutAttrToShaderAttrMap) {
    item.first.first->_addVertexArray(myRsrc);
  }

  if (iboPtr) {
    iboPtr->_addVertexArray(myRsrc);
  }
}

void GLVertexArray::_setVboLayoutAttrs(GLShader* shader,
                                       const VboAndLayoutPair& vboLayout,
                                       const VboAttrToShaderAttrList& attrPairs,
                                       const size_t numInstancesPerAttr) {
  auto vbo = vboLayout.first;
  auto layout = vboLayout.second;
  RUNTIME_EX_ASSERT(
      vboLayout.second != nullptr || vboLayout.first->getNumBufferLayouts() == 1,
      "Cannot initialize vertex array - the vbo must have exactly 1 layout attached, but "
      "it has " +
          std::to_string(vboLayout.first->getNumBufferLayouts()) + " buffer layouts");

  if (layout == nullptr) {
    layout = vbo->getBufferLayoutAtIndex(0);
  }

  if (!attrPairs.size()) {
    // going to attempt to add all attributes in the vbo's layout and
    // assuming that the name of the vbo attribute is the same name/type
    // as the vertex attr in the shader.
    vbo->_bindToShaderInternal(shader, layout, "", "", numInstancesPerAttr);
  } else {
    for (auto& attrPair : attrPairs) {
      vbo->_bindToShaderInternal(
          shader, layout, attrPair.first, attrPair.second, numInstancesPerAttr);
    }
  }

  _addVertexBuffer(vbo, layout, numInstancesPerAttr > 0);

  _boundVboPtr.first = vbo;
  _boundVboPtr.second = layout;
}

std::tuple<GLShaderShPtr, GLint, GLint, GLint> GLVertexArray::_preInitialize(
    GLRenderer* renderer) {
  // TODO(croot): make this thread safe?
  validateRenderer(__FILE__, __LINE__, renderer);

  RUNTIME_EX_ASSERT(renderer->hasBoundShader(),
                    "Cannot initialize vertex array object. A shader needs to be bound "
                    "to the renderer for vertex "
                    "array initialization.");

  GLShaderShPtr shaderPtr = renderer->getBoundShader();

  _clearCaches();

  GLint currVao, currVbo, currIbo;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &currVao));
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &currVbo));
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &currIbo));

  MAPD_CHECK_GL_ERROR(glBindVertexArray(_vao));

  return std::make_tuple(shaderPtr, currVao, currVbo, currIbo);
}

void GLVertexArray::_postInitialize(const GLIndexBufferShPtr& iboPtr,
                                    GLint currVao,
                                    GLint currVbo,
                                    GLint currIbo) {
  if (iboPtr) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, iboPtr->getId()));
  }
  _boundIboPtr.set(iboPtr);

  if (currVao != static_cast<GLint>(_vao)) {
    MAPD_CHECK_GL_ERROR(glBindVertexArray(currVao));
  }

  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, currVbo));
  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, currIbo));

  setUsable();
}

void GLVertexArray::_initialize(const VboAttrToShaderAttrMap& vboAttrToShaderAttrMap,
                                const GLIndexBufferShPtr& iboPtr,
                                GLRenderer* renderer) {
  auto preInitData = _preInitialize(renderer);
  auto shader = std::get<0>(preInitData);

  for (auto& item : vboAttrToShaderAttrMap) {
    const GLVertexBufferShPtr& vbo = item.first;
    const VboAttrToShaderAttrList& attrPairs = item.second;

    _setVboLayoutAttrs(shader.get(), std::make_pair(vbo, nullptr), attrPairs);
  }

  _postInitialize(iboPtr,
                  std::get<1>(preInitData),
                  std::get<2>(preInitData),
                  std::get<3>(preInitData));
  _setDirtyFlag(false);
}

void GLVertexArray::_initialize(
    const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
    const GLIndexBufferShPtr& iboPtr,
    GLRenderer* renderer) {
  auto preInitData = _preInitialize(renderer);
  auto shader = std::get<0>(preInitData);

  for (auto& item : vboLayoutAttrToShaderAttrMap) {
    _setVboLayoutAttrs(shader.get(), item.first, item.second);
  }

  _postInitialize(iboPtr,
                  std::get<1>(preInitData),
                  std::get<2>(preInitData),
                  std::get<3>(preInitData));
  _setDirtyFlag(false);
}

void GLVertexArray::_initialize(const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                                const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                                const size_t numInstancesPerAttr,
                                const GLIndexBufferShPtr& instancedIboPtr,
                                GLRenderer* renderer) {
  auto preInitData = _preInitialize(renderer);
  auto shader = std::get<0>(preInitData);

  for (auto& item : instancedAttrMap) {
    _setVboLayoutAttrs(shader.get(), item.first, item.second);
  }

  for (auto& item : instancesAttrMap) {
    _setVboLayoutAttrs(shader.get(), item.first, item.second, numInstancesPerAttr);
  }

  _postInitialize(instancedIboPtr,
                  std::get<1>(preInitData),
                  std::get<2>(preInitData),
                  std::get<3>(preInitData));
  _setDirtyFlag(false);
}

void GLVertexArray::_addVertexBuffer(const GLVertexBufferShPtr& vbo,
                                     const GLBufferLayoutShPtr& layout,
                                     const bool isInstancesBuffer) {
  auto itr = _usedVbos.find(vbo.get());
  auto data = vbo->getBufferLayoutData(layout);
  if (itr != _usedVbos.end()) {
    CHECK(!itr->second.vboPtr.expired());
    CHECK(isInstancesBuffer == itr->second.isInstancesVbo);
    itr->second.layouts.insert({layout, std::move(data)});
  } else {
    auto emplacertn = _usedVbos.emplace(std::piecewise_construct,
                                        std::forward_as_tuple(vbo.get()),
                                        std::forward_as_tuple());
    CHECK(emplacertn.second);
    emplacertn.first->second.vboPtr = vbo;
    emplacertn.first->second.layouts.insert({layout, std::move(data)});
    emplacertn.first->second.isInstancesVbo = isInstancesBuffer;
  }

  auto numVboVertices = vbo->numVertices(layout);

  if (isInstancesBuffer) {
    if (_numInstancesCache.isEmpty() || numVboVertices < _numInstancesCache.count) {
      _numInstancesCache.set(numVboVertices, vbo, layout);
    }
  } else {
    if (_numVerticesCache.isEmpty() || numVboVertices < _numVerticesCache.count) {
      _numVerticesCache.set(numVboVertices, vbo, layout);
    }
  }
}

void GLVertexArray::_deleteAllBufferRsrcs() {
  GLVertexBufferShPtr vboPtr;
  for (auto& vboInfo : _usedVbos) {
    vboPtr = vboInfo.second.vboPtr.lock();
    if (vboPtr) {
      vboPtr->_deleteVertexArray(this);
      _setDirtyFlag(true);
    }
  }
  _usedVbos.clear();

  auto iboPtr = _boundIboPtr.getSharedPtr();
  if (iboPtr) {
    iboPtr->_deleteVertexArray(this);
    _setDirtyFlag(true);
  }
  _boundIboPtr.reset();
}

void GLVertexArray::_syncWithVBOs() {
  // TODO(croot): We currently don't maintain any synchronization
  // when VBOs change under the hood. This function needs to be
  // called to make sure the VAO stays up-to-date with the vbos
  // it uses. This is kinda ugly. We may want to keep a pointer
  // in the vbo to update any attached VAOs on the fly. That or
  // remove the # of items/vertices in the vao.
  // size_t numVboItems, numVboVertices;
  size_t numVboVertices;

  _numVerticesCache.clear();
  _numInstancesCache.clear();

  GLVertexBufferShPtr vboPtr;

  std::vector<const GLVertexBuffer*> vbosToDelete;
  for (auto& vboData : _usedVbos) {
    vboPtr = vboData.second.vboPtr.lock();
    if (vboPtr) {
      for (auto& layoutData : vboData.second.layouts) {
        numVboVertices = vboPtr->numVertices(layoutData.first);

        if (vboData.second.isInstancesVbo) {
          if (_numInstancesCache.isEmpty() || numVboVertices < _numInstancesCache.count) {
            _numInstancesCache.set(numVboVertices, vboPtr, layoutData.first);
          }
        } else {
          if (_numVerticesCache.isEmpty() || numVboVertices < _numVerticesCache.count) {
            _numVerticesCache.set(numVboVertices, vboPtr, layoutData.first);
          }
        }
      }
    } else {
      vbosToDelete.push_back(vboData.first);
    }
  }

  for (auto vboData : vbosToDelete) {
    _usedVbos.erase(vboData);
  }
}

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering
