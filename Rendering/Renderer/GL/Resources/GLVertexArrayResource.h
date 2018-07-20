#ifndef RENDERING_GL_RESOURCES_GLVERTEXARRAYRESOURCE_H_
#define RENDERING_GL_RESOURCES_GLVERTEXARRAYRESOURCE_H_

#include "../TypeGL.h"
#include "GLVertexArray.h"

namespace Rendering {
namespace GL {
namespace Resources {

template <class... Args>
class GLVertexArrayResource {
 public:
  virtual ~GLVertexArrayResource() { _cleanupResource(); }

 protected:
  void _cleanupResource() { _deleteAllVertexArrays(); }

  size_t _vaoSize() {
    _cleanupVaoRefs();
    return _vaoRefs.size();
  }

  bool _validateOneVaoInUse(Args... args) {
    _cleanupVaoRefs();
    auto sz = _vaoRefs.size();
    CHECK(!sz || !_vaoRefs.begin()->second.expired());
    return sz == 0 ||
           (sz == 1 && _doesVaoUseThisResource(_vaoRefs.begin()->second.lock(), args...));
  }

  void _markVertexArraysDirty(Args... args) {
    GLVertexArrayShPtr vaoPtr;
    std::vector<GLVertexArray*> vaosToDelete;
    for (auto& vao : _vaoRefs) {
      vaoPtr = vao.second.lock();
      if (vaoPtr && _doesVaoUseThisResource(vaoPtr, args...)) {
        _setVaoDirtyFlag(vaoPtr, true);
      } else {
        vaosToDelete.push_back(vao.first);
      }
    }

    for (auto& vaoPtr : vaosToDelete) {
      _vaoRefs.erase(vaoPtr);
    }
  }

  void _cleanupVaoRefs() {
    GLVertexArrayShPtr vaoPtr;
    std::vector<GLVertexArray*> vaosToDelete;
    for (auto& vao : _vaoRefs) {
      if (vao.second.expired()) {
        vaosToDelete.push_back(vao.first);
      }
    }

    for (auto& vaos : vaosToDelete) {
      _vaoRefs.erase(vaos);
    }
  }

 private:
  virtual bool _doesVaoUseThisResource(const GLVertexArrayShPtr& vao, Args... args) = 0;
  virtual bool _doesVaoReferenceThisResource(const GLVertexArrayShPtr& vao) = 0;
  virtual void _setVaoDirtyFlag(GLVertexArrayShPtr& vao, const bool dirtyFlag) = 0;

  void _addVertexArray(GLVertexArrayShPtr& vao) {
    CHECK(vao);

    // NOTE: the using the following call will handle the edge case where a vao
    // was deleted, and therefore the wk ptr in the map is set to expired,
    // but then a new vao was created using the same address, and uses the same
    // vertex array resource, so we need to overwrite that wk ptr with a
    // new wk ptr.
    _vaoRefs[vao.get()] = vao;
  }

  void _deleteVertexArray(GLVertexArray* vao) {
    _cleanupVaoRefs();
    _vaoRefs.erase(vao);
  }

  void _deleteAllVertexArrays() {
    GLVertexArrayShPtr vaoPtr;

    for (auto& vao : _vaoRefs) {
      vaoPtr = vao.second.lock();

      // set the vao to dirty if it is referencing this
      // vao resource.
      // Note, we're calling a _doesVaoReferenceThisResouce()
      // instead of the _doesVaoUseThisResource() here because
      // this function is called during destruction, whick means
      // the weak_ptr the vao hangs onto is expired prior to the
      // destructors being called, so _doesVaoUseThisResource()
      // would return false. The _doesVaoReferenceThisResource()
      // returns true whether or not a weak_ptr is expired or not.
      if (vaoPtr && _doesVaoReferenceThisResource(vaoPtr)) {
        _setVaoDirtyFlag(vaoPtr, true);
      }
    }

    _vaoRefs.clear();
  }

  std::map<GLVertexArray*, GLVertexArrayWkPtr> _vaoRefs;

  friend class ::Rendering::GL::GLResourceManager;
  friend class ::Rendering::GL::Resources::GLVertexArray;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLVERTEXARRAYRESOURCE_H_
