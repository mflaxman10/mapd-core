#ifndef RENDERING_GL_OPENGLDRIVER_H_
#define RENDERING_GL_OPENGLDRIVER_H_

#include "../../DriverInstance.h"
#include "egl/Types.h"

namespace Rendering {
namespace GL {

namespace EGL {
class EglGLPlatform;
}

/**
 * Base class for OpenGL driver implementations. Handles some of the common required
 * methods that are not implementation specific.
 * */
class OpenGLDriver : public BaseDriver {
 public:
  OpenGLDriver();
  virtual ~OpenGLDriver();

 private:
  std::string _getName() const final { return "OpenGL"; }

  uint32_t _getNumGpus() const final;
  bool _queryCapability(const DriverCapability cap) const final;

  // From BaseDriver
  DeviceContextShPtr _createDeviceContext(
      const Settings::WindowSettings& windowSettings,
      const Settings::RendererSettings& rendererSettings) final;

  std::string _getShaderTypeDefinesMacro() const override;
  std::string _getShaderExtensionStr() const override;

  // OpenGLDriver
  void _initializePlatform();
  void _createResourceManager(DeviceContextShPtr deviceCtxPtr);
  void _initExtensionsAndCapabilities();
  bool _supportsGLExtension(const std::string& extension) const;
  bool _supportsSpirvExtension(const std::string& extension) const;

  std::set<std::string> _supportedGLExtensions;
  std::set<std::string> _supportedSpirvExtensions;
  std::set<DriverCapability> _driverCapabilities;
  std::string _shaderExtensionStr;

  // Keep Egl specifics in a separate platform class
  EglPlatformUqPtr _platformPtr;
};
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_BASEGLDRIVER_H_
