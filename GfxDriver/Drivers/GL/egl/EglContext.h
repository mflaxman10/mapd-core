#ifndef GFXDRIVER_GL_EGL_EGLCONTEXT_H_
#define GFXDRIVER_GL_EGL_EGLCONTEXT_H_

#include <EGL/egl.h>

#include "../OpenGLContext.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

class EglContext : public OpenGLContext {
 public:
  explicit EglContext(const BaseDriver& driver,
                      const RendererSettings& settings,
                      const DeviceId gpuId);
  ~EglContext() override;

  // from DeviceContext
  DeviceId getGpuId() const override { return _gpuId; }

 private:
  void _createContext(EglWindowShPtr window,
                      const MajorMinorPair& eglVersion,
                      const MajorMinorPair& glVersion);

  void _makeActiveOnCurrentThreadImpl() final;
  void _makeInactiveImpl() final;

  EglWindowShPtr _eglWindowPtr;
  EGLContext _eglContext;
  uint32_t _gpuId;

  friend class EglPlatform;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_EGL_EGLCONTEXT_H_
