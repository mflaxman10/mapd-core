#ifndef GFXDRIVER_DRIVERINSTANCE_H_
#define GFXDRIVER_DRIVERINSTANCE_H_

#include "Enums.h"
#include "Types.h"

#include "Settings/Types.h"
#include "ShaderCompiler/Types.h"

#include <cstdint>
#include <string>
#include <thread>

namespace GfxDriver {

/**
 * Maximum number of render devices currently supported by the GfxDriver api.
 * */
const uint32_t maxRenderDevices = 32;

/**
 * Public interface for selecting and configuring the graphics driver,
 * including enumerating physical Gpu device count and configuring logical
 * devices for rendering. In OpenGL a logical device corresponds to an OpenGL Context.
 * In Vulkan a Device corresponds to a VkDevice.
 *
 * The concrete DriverInstance acts as a public fascade on private implementation classes.
 */
class DriverInstance {
 public:
  explicit DriverInstance(DriverType type, uint32_t startGpu);
  ~DriverInstance();

  uint32_t getNumGpus() const;
  bool queryCapability(DriverCapability cap) const;
  std::string getName() const;

  //! Initialize driver specific builtins in the ShaderManager
  void initShaderManager(ShaderManager& shaderMgr) const;

  //! Configure device for rendering.
  DeviceContextUqPtr createDeviceContext(
      const Settings::WindowSettings& windowSettings,
      const Settings::RendererSettings& rendererSettings,
      const ShaderManager& shaderMgr);

  DriverInstance() = delete;
  DriverInstance(const DriverInstance&) = delete;
  DriverInstance& operator=(const DriverInstance&) = delete;

 private:
  static const std::thread::id _mainThread;

  BaseDriverUqPtr _driverPtr;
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

  /**
   * Methods in the public scope are primarily for access by created DeviceContexts
   * and should not change the internal state of the driver implementation.
   * If you can't make it const, it probably shouldn't be here!
   * */
  virtual std::string getName() const = 0;

  virtual bool queryCapability(const DriverCapability cap) const = 0;
  virtual uint32_t getNumGpus() const = 0;

 private:
  virtual DeviceContextUqPtr _createDeviceContext(
      const BaseDriver& driver,
      const Settings::WindowSettings& windowSettings,
      const Settings::RendererSettings& rendererSettings) = 0;

  virtual std::string _getShaderTypeDefinesMacro() const = 0;
  virtual std::string _getShaderExtensionStr() const = 0;

  friend class DriverInstance;
};

}  // namespace GfxDriver

#endif  // GFXDRIVER_DRIVERINSTANCE_H_
