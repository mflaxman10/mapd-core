#ifndef GFXDRIVER_GL_OPENGLDRIVER_H_
#define GFXDRIVER_GL_OPENGLDRIVER_H_

#include "../../DriverInstance.h"
#include "egl/Types.h"

namespace GfxDriver {
namespace GL {

/**
 * Base class for OpenGL driver implementations. Handles some of the common required
 * methods that are not implementation specific.
 * */
class OpenGLDriver : public BaseDriver {
 public:
  explicit OpenGLDriver(uint32_t startGpu);
  virtual ~OpenGLDriver();

  // from BaseDriver
  std::string getName() const final { return "OpenGL"; }

  uint32_t getNumGpus() const final;
  bool queryCapability(const DriverCapability cap) const final;

  OpenGLDriver() = delete;

 private:
  // From BaseDriver
  DeviceContextShPtr _createDeviceContext(
      const BaseDriverShPtr prnt,
      const Settings::WindowSettings& windowSettings,
      const Settings::RendererSettings& rendererSettings) final;

  std::string _getShaderTypeDefinesMacro() const override;
  std::string _getShaderExtensionStr() const override;

  // OpenGLDriver
  void _initializePlatform(uint32_t startGpu);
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
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_BASEGLDRIVER_H_
