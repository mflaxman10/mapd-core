#pragma once
#include <memory>
#include <set>
#include <string>

#include "GfxDriver/DriverInstance.h"

namespace GfxDriver {
namespace GL {

class EglPlatform;

/**
 * Base class for OpenGL driver implementations. Handles some of the common required
 * methods that are not implementation specific.
 * */
class OpenGLDriver : public BaseDriver {
 public:
  OpenGLDriver();
  ~OpenGLDriver() override;

  // from BaseDriver
  std::string getName() const final { return "OpenGL"; }

  uint32_t getNumGpus() const final;
  bool queryCapability(const DriverCapability cap) const final;

 private:
  // From BaseDriver
  DeviceContextUqPtr createDeviceContextInternal(const omnisci::UUID& uuid,
                                                 const DeviceId gpu_id,
                                                 const BaseDriver& driver,
                                                 const ShaderManager& shader_mgr) final;

  std::string getShaderTypeDefinesMacro() const override;
  std::string getShaderExtensionStr() const override;

  // OpenGLDriver
  void initializePlatform();
  void createResourceManager(DeviceContextShPtr device_context);
  void initExtensionsAndCapabilities();
  bool supportsGLExtension(const std::string& extension) const;
  bool supportsSpirvExtension(const std::string& extension) const;

  std::set<std::string> supported_gl_extensions_;
  std::set<std::string> supported_spirv_extensions_;
  std::set<DriverCapability> driver_capabilities_;
  std::string shader_extension_str_;

  std::unique_ptr<EglPlatform> platform_;
};
}  // namespace GL
}  // namespace GfxDriver
