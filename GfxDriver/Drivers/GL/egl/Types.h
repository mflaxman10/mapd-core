#ifndef GFXDRIVER_GL_EGL_TYPES_H_
#define GFXDRIVER_GL_EGL_TYPES_H_

#include <memory>

namespace GfxDriver {
namespace GL {

class EglDisplay;
using EglDisplayWkPtr = std::weak_ptr<EglDisplay>;
using EglDisplayShPtr = std::shared_ptr<EglDisplay>;

class EglDisplayManager;
using EglDisplayManagerUqPtr = std::unique_ptr<EglDisplayManager>;

struct EglDeviceInfo;
using EglDeviceInfoShPtr = std::shared_ptr<EglDeviceInfo>;

class EglWindow;
using EglWindowShPtr = std::shared_ptr<EglWindow>;

class EglContext;
using EglContextWkPtr = std::weak_ptr<EglContext>;
using EglContextShPtr = std::shared_ptr<EglContext>;

class EglPlatform;
using EglPlatformUqPtr = std::unique_ptr<EglPlatform>;

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_EGL_TYPES_H_
