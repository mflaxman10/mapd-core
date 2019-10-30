#pragma once

#include <map>

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Types.h"
#include "Shared/uuid.h"

namespace GfxDriver {
namespace Vulkan {

class Instance : boost::noncopyable {
 public:
  explicit Instance(const NameVector& req_instance_extensions,
                    const NameVector& validation_layers);
  Instance() = delete;
  ~Instance();

  const VkInstance getHandle() const { return vk_instance_; }

  uint32_t getNumGpus();

  // Find the PhysicalDevice that corresponds to the specified UUID and configure it
  // for rendering (provided it is suitable)
  DeviceUqPtr createDeviceMatchingUUID(const omnisci::UUID uuid);

 private:
  VkInstance vk_instance_;
  std::map<omnisci::UUID, PhysicalDeviceUqPtr> physical_devices_;

 private:
  void setupDebugCallback();
  bool checkValidationLayerSupport();

  // Device management
  void enumerateDevices();
  bool isDeviceSuitable(const PhysicalDevice& device) const;
};

}  // namespace Vulkan
}  // namespace GfxDriver
