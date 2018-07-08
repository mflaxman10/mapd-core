#ifndef RENDERING_GL_EGL_EGLRENDERERFACTORY_H_
#define RENDERING_GL_EGL_EGLRENDERERFACTORY_H_

#include "../../../RendererFactory.h"
#include "EglDisplayManager.h"

namespace Rendering {
namespace GL {
namespace EGL {

class EglRendererFactoryImpl : public BaseRendererFactoryImpl {
 public:
  ~EglRendererFactoryImpl() = default;

 protected:
  EglRendererFactoryImpl() = default;

  std::string getName() const final;
  size_t getNumGpus() const final;
  size_t getNumGpus(const Settings::WindowSettings& settings) const final;

  WindowShPtr createWindow(const Settings::WindowSettings& settings) final;
  RendererShPtr createRenderer(const Settings::RendererSettings& settings) final;

 private:
  EglDisplayManager _displayMgr;

  friend class ::Rendering::RendererFactory;
};

}  // namespace EGL
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_EGL_EGLRENDERERFACTORY_H_
