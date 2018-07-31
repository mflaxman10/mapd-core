#ifndef RENDERING_GL_EGL_EGLGLRENDERER_H_
#define RENDERING_GL_EGL_EGLGLRENDERER_H_

#include "../GLRenderer.h"
#include "Types.h"

namespace Rendering {
namespace GL {
namespace EGL {

class EglGLRenderer : public GLRenderer {
 public:
  ~EglGLRenderer();

  EglDisplayShPtr getEGLDisplayPtr() const { return _dpyPtr; }
  EGLContext getEGLContext() const { return _eglCtx; }

 private:
  EglGLRenderer(const RendererSettings& settings);

  /** initialize function called by parent class **/
  void initializeGL() final;

  void _initEGLDisplay(const EglGLWindow* window);
  EGLConfig _chooseEGLConfig(const EglGLWindow* window);

  bool _verifyWindowIsAttachable(const WindowShPtr window) final;

  void _makeActiveOnCurrentThreadImpl() final;
  void _makeInactiveImpl() final;

  EglDisplayShPtr _dpyPtr;
  EGLContext _eglCtx;

  friend class EglRendererFactoryImpl;
  friend class EglGLWindow;
};

}  // namespace EGL
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_EGL_EGLGLRENDERER_H_
