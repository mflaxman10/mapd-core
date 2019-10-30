#pragma once

#include <memory>
#include <vector>

#include <vulkan/vulkan.h>

namespace GfxDriver {
namespace Vulkan {

using NameVector = std::vector<const char*>;

class Platform;
using PlatformUqPtr = std::unique_ptr<Platform>;

class Instance;
using InstanceUqPtr = std::unique_ptr<Instance>;

class PhysicalDevice;
using PhysicalDeviceUqPtr = std::unique_ptr<PhysicalDevice>;

class Device;
using DeviceUqPtr = std::unique_ptr<Device>;

class DeviceMemoryMgr;
using DeviceMemoryMgrUqPtr = std::unique_ptr<DeviceMemoryMgr>;

}  // namespace Vulkan
}  // namespace GfxDriver
