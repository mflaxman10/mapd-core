#pragma once

#include <cstdint>
#include <string_view>
#include <thread>
#include <vector>

#include <boost/noncopyable.hpp>

#include "GfxDriver/Enums.h"
#include "GfxDriver/GfxContext.h"
#include "GfxDriver/Types.h"
#include "Shared/DeviceGroup.h"
#include "Shared/uuid.h"

namespace gfx {

/**
 * Maximum number of render devices currently supported by the GfxDriver api.
 * */
constexpr uint32_t g_max_num_render_devices = 32;

/**
 * Public interface for selecting and configuring the graphics driver,
 * including enumerating physical Gpu device count and configuring logical
 * devices for rendering. In OpenGL a logical device corresponds to an OpenGL Context.
 * In Vulkan a Device corresponds to a VkDevice.
 *
 * The concrete DriverInstance acts as a public fascade on private implementation classes.
 */
class DriverInstance : boost::noncopyable {
 public:
  explicit DriverInstance(DriverType type, const GfxContext& gfx_context);
  DriverInstance() = delete;
  ~DriverInstance();

  uint32_t getNumGpus() const;

  // Get DeviceGroup representing all supported devices in the system
  const omnisci::DeviceGroup& getDeviceGroup() const;

  // Retrieve a vector of all available device UUIDs. This is useful for allowing
  // DeviceContext creation without Cuda and DeviceGroups
  std::vector<omnisci::UUID> getUUIDs() const;

  bool queryCapability(DriverCapability capability) const;
  std::string_view getName() const;
  DriverType getType() const;

  //! Initialize driver specific builtins in the ShaderManager
  void initShaderManager(ShaderManager& shader_mgr) const;

  //! Configure device for rendering.
  DeviceContextUqPtr createDeviceContext(
      const omnisci::UUID& uuid,     //!< Hardware UUID for API pairing
      const DeviceId gpu_id) const;  //!< Currently the Cuda ID for fallback pairing

 private:
  static const std::thread::id main_thread_id_;

  BaseDriverUqPtr driver_;
  DriverType driver_type_;
  const GfxContext& gfx_context_;
  omnisci::DeviceGroup device_group_;
};

/**
 * Base class for Driver implementations. Implementations are private to
 * the GfxDriver library and instantiated by the DriverInstance public class.
 * */
class BaseDriver : boost::noncopyable {
 public:
  BaseDriver() = default;
  virtual ~BaseDriver() = default;

  /**
   * Methods in the public scope are primarily for access by created DeviceContexts
   * and should not change the internal state of the driver implementation.
   * If you can't make it const, it probably shouldn't be here!
   * */
  virtual std::string_view getName() const = 0;

  virtual bool queryCapability(const DriverCapability capability) const = 0;
  virtual uint32_t getNumGpus() const = 0;

 private:
  virtual std::vector<omnisci::UUID> getUUIDs() const = 0;

  virtual DeviceContextUqPtr createDeviceContextInternal(const omnisci::UUID& uuid,
                                                         const DeviceId gpu_id,
                                                         const BaseDriver& driver) = 0;

  virtual std::string_view getShaderExtensionStr() const = 0;

  friend class DriverInstance;
};

}  // namespace gfx
