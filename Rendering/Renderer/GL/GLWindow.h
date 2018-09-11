#ifndef RENDERING_GL_GLWINDOW_H_
#define RENDERING_GL_GLWINDOW_H_

#include <glbinding/gl/enum.h>
#include "../../Window.h"
#include "Resources/Types.h"

namespace Rendering {

using Objects::Viewport;
using Settings::WindowSettings;

namespace GL {

class GLWindow : public Window {
 public:
  virtual ~GLWindow();

  virtual int32_t getGpuId() const = 0;

  // TODO(croot): what if we want to blit a color, depth and/or stencil buffer?
  void blitFramebuffer(const Resources::GLFramebufferShPtr& fbo,
                       gl::GLenum attachment,
                       const Viewport& srcFboBounds,
                       const Viewport& dstFboBounds,
                       gl::GLenum filter = gl::GL_NEAREST);

  // TODO(croot): what if we want to blit a color, depth and/or stencil buffer?
  void blitFramebuffer(const Resources::GLFramebufferShPtr& fbo,
                       gl::GLenum attachment,
                       int srcFboX,
                       int srcFboY,
                       int srcFboWidth,
                       int srcFboHeight,
                       int dstFboX,
                       int dstFboY,
                       int dstFboWidth,
                       int dstFboHeight,
                       gl::GLenum filter = gl::GL_NEAREST);

 protected:
  explicit GLWindow(const WindowSettings& windowSettings);
};

}  // namespace GL

}  // namespace Rendering

#endif  // RENDERING_GL_GLWINDOW_H_
