#ifndef GFXDRIVER_VULKAN_TYPES_H_
#define GFXDRIVER_VULKAN_TYPES_H_

#include <vulkan/vulkan.h>

#include <memory>
#include <vector>

namespace GfxDriver {
namespace Vulkan {

using NameVector = std::vector<const char*>;
using UUID_t = uint8_t[VK_UUID_SIZE];

class VulkanDriver;
using VulkanDriverShPtr = std::shared_ptr<VulkanDriver>;

class Platform;
using PlatformUqPtr = std::unique_ptr<Platform>;

class Instance;
using InstanceUqPtr = std::unique_ptr<Instance>;

class BaseVulkanWSI;
using BaseVulkanWSIShPtr = std::shared_ptr<BaseVulkanWSI>;

class PhysicalDevice;
using PhysicalDeviceShPtr = std::shared_ptr<PhysicalDevice>;

class Device;
using DeviceShPtr = std::shared_ptr<Device>;
using DeviceWkPtr = std::weak_ptr<Device>;

class DeviceMemoryMgr;
using DeviceMemoryMgrShPtr = std::shared_ptr<DeviceMemoryMgr>;

class StagingContext;
using StagingContextShPtr = std::shared_ptr<StagingContext>;

}  // namespace Vulkan
}  // namespace GfxDriver

#endif  // GFXDRIVER_VULKAN_TYPES_H_
