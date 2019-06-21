#ifndef GFXDRIVER_GL_RESOURCES_GLVERTEXARRAYRESOURCE_H_
#define GFXDRIVER_GL_RESOURCES_GLVERTEXARRAYRESOURCE_H_

#include "GLVertexArray.h"

namespace GfxDriver {
namespace GL {

template <class... Args>
class GLVertexArrayResource {
 public:
  virtual ~GLVertexArrayResource() {}

 protected:
  void _markVertexArraysDirty(Args... args) {
    for (auto& vaoPtr : _vaoRefs) {
      if (vaoPtr && _doesVaoUseThisResource(vaoPtr, args...)) {
        vaoPtr->setDirtyFlag();
      }
    }
  }

  void _cleanupResource() { _vaoRefs.clear(); }

 private:
  virtual bool _doesVaoUseThisResource(const GLVertexArray* vaoPtr, Args... args) = 0;

  void _addVertexArray(GLVertexArray* vaoPtr) {
    CHECK(vaoPtr);
    _vaoRefs.insert(vaoPtr);
  }

  void _removeVertexArray(GLVertexArray* vaoPtr) {
    CHECK(vaoPtr);
    _vaoRefs.erase(vaoPtr);
  }

  std::set<GLVertexArray*> _vaoRefs;

  friend class ::GfxDriver::GL::GLResourceManager;
  friend class ::GfxDriver::GL::GLVertexArray;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLVERTEXARRAYRESOURCE_H_
