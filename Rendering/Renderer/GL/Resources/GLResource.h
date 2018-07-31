#ifndef RENDERING_GL_RESOURCES_GLRESOURCE_H_
#define RENDERING_GL_RESOURCES_GLRESOURCE_H_

#include "../../../RenderError.h"
#include "../Types.h"

#include "Enums.h"
#include "Types.h"

#include <glbinding/gl/types.h>
#include "../State/GLBindState.h"

#include <glog/logging.h>
#include <thread>

namespace Rendering {
namespace GL {
namespace Resources {

class GLResource {
 public:
  virtual ~GLResource() {}

  GLResourceType getResourceType() const { return _rsrcType; }
  UniqueResourceId getRsrcId() const;
  virtual gl::GLuint getId() const = 0;
  virtual gl::GLenum getTarget() const = 0;

  bool isUsable() const;
  bool isUsableOnThread() const;

  GLRendererShPtr getGLRendererShPtr_deprecated();
  GLResourceManagerShPtr getGLResourceManager();

  Renderer* getRenderer();

 protected:
  GLResource(const RendererWkPtr& rendererPtr, GLResourceType rsrcType);

  RendererWkPtr _rendererPtr;

  GLRenderer* getGLRenderer();

  void setUsable() { _usable = true; }
  void setUnusable() { _usable = false; }

  void validateRenderer_maybe_deprecate(const char* filename,
                                        int lineno,
                                        bool checkThread = true);
  void validateUsability(const char* filename, int lineno, bool checkThread = true);

  // Does not check renderer or thread
  void isUsable(const char* filename, int lineno) const;

  void cleanupResource();

  const GLResourceShPtr getSharedResourceFromPtr(const GLResource* rsrc);

  template <typename GLResourceType>
  const std::shared_ptr<GLResourceType> getSharedResourceFromTypePtr(
      const GLResourceType* rsrc) {
    return std::dynamic_pointer_cast<GLResourceType>(getSharedResourceFromPtr(rsrc));
  }

 private:
  virtual void _cleanupResource() = 0;

  /**
   * Only called in the case where the owner of this object hangs onto it longer than the
   * renderer. In other words, the owning renderer was deleted first. So this function
   * should just invalidate any member variables that need to be emptied as a result.
   */
  virtual void _makeEmpty() = 0;

  bool _usable;
  GLResourceType _rsrcType;
  ResourceId _rsrcId;

  friend class ::Rendering::GL::State::GLBindState;
  friend class ::Rendering::GL::GLResourceManager;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLRESOURCE_H_
