#ifndef RENDERING_DRIVERINSTANCE_H_
#define RENDERING_DRIVERINSTANCE_H_

#include "Settings/Types.h"
#include "ShaderCompiler/Types.h"
#include "Types.h"

#include <cstdint>
#include <string>
#include <thread>

namespace Rendering {

/**
 * Maximum number of render devices currently supported by the GfxDriver api.
 * */
const uint32_t maxRenderDevices = 32;

/**
 * Optional capability flags that can be retrieved via queryCapability. These
 * allow checking for features that we will take advantage of if available like
 * 64-bit vertex attributes and pipeline statistics, along with in-development
 * features such as Spir-V support. If an optional feature becomes mandatory, the
 * flag will be deprecated and later removed.
 * */
enum class DriverCapability : uint8_t {
  Int64VertexAttribs,
  NoError,
  SpirV,
  PipelineStats,
  ShaderAtomicCounter,
  ExternalMemoryObject,
  ExternalSemaphore
};

/**
 * Public interface for selecting and configuring the graphics driver,
 * including interogating physical Gpu device count and configuring logical
 * devices for rendering. In OpenGL a logical device corresponds to an OpenGL Context.
 * In Vulkan a Device corresponds to a VkDevice.
 *
 * The concrete DriverInstance acts as a public fascade on private implementation classes.
 */
class DriverInstance {
 public:
  explicit DriverInstance(DriverType type, ShaderCompiler::BuilderShPtr shaderBuilder);
  ~DriverInstance();

  bool queryCapability(const DriverCapability cap) const;

  uint32_t getNumGpus() const;

  //! Configure device for rendering.
  DeviceContextShPtr createDeviceContext(
      const Settings::WindowSettings& windowSettings,
      const Settings::RendererSettings& rendererSettings);

  DriverInstance() = delete;
  DriverInstance(const DriverInstance&) = delete;
  DriverInstance& operator=(const DriverInstance&) = delete;

 private:
  static const std::thread::id _mainThread;

  BaseDriverUqPtr _driverPtr;
  ShaderCompiler::BuilderShPtr _shaderBuilder;
};

/**
 * Base class for Driver implementations. Implementations are private to
 * the GfxDriver library and instantiated by the DriverInstance public class.
 * */
class BaseDriver {
 public:
  BaseDriver() = default;
  virtual ~BaseDriver() = default;

  BaseDriver(const BaseDriver&) = delete;
  BaseDriver& operator=(const BaseDriver&) = delete;

 private:
  virtual std::string _getName() const = 0;

  virtual bool _queryCapability(const DriverCapability cap) const = 0;
  virtual uint32_t _getNumGpus() const = 0;

  virtual DeviceContextShPtr _createDeviceContext(
      const Settings::WindowSettings& windowSettings,
      const Settings::RendererSettings& rendererSettings) = 0;

  virtual std::string _getShaderTypeDefinesMacro() const = 0;
  virtual std::string _getShaderExtensionStr() const = 0;

  friend class DriverInstance;
};

}  // namespace Rendering

#endif  // RENDERING_DRIVERINSTANCE_H_
