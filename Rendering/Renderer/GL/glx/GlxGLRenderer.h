#ifndef RENDERING_GL_GLX_GLXGLRENDERER_H_
#define RENDERING_GL_GLX_GLXGLRENDERER_H_

#include <glbinding/ContextHandle.h>
#include "../GLRenderer.h"
#include "Types.h"

namespace Rendering {
namespace GL {
namespace GLX {

class GlxGLRenderer : public GLRenderer {
 public:
  GlxGLRenderer(const RendererSettings& settings);
  ~GlxGLRenderer();

  glbinding::ContextHandle getGLXContext() const;
  X11DisplayShPtr getXDisplayPtr() const;
  int getXScreenId() const;

  /** for CROOT testing **/
  FbConfigShPtr getFbConfigPtr() const;

 private:
  /** The glX rendering context. */
  glbinding::ContextHandle _glxContext;

  /** The X11 Display Connection **/
  DisplayScreenPair _dpyConnection;

  /** CROOT - for testing **/
  FbConfigShPtr _fbConfigPtr;

  /** initialize function called by parent class **/
  void initializeGL() final;

  void _initXDisplay(const GlxGLWindow* primaryWindow);
  FbConfigShPtr _chooseFbConfig(const GlxGLWindow* primaryWindow);

  bool _verifyWindowIsAttachable(const Window* window) final;

  void _makeActiveOnCurrentThreadImpl(Window* glWindow) final;
  void _makeInactiveImpl() final;

  friend class GlxGLWindow;
};

}  // namespace GLX
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_GLX_GLXGLRENDERER_H_
