#pragma once

#include <array>
#include <sstream>
#include <vector>

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/DeviceLimits.h"
#include "GfxDriver/Enums.h"
#include "GfxDriver/Types.h"
#include "Shared/uuid.h"

#define TEST_MEMORY_BUDGET_EXT 0

using CStrVector = std::vector<const char*>;

namespace gfx {

struct QueueFamilyIndices {
  static constexpr int32_t kUnitialized = -1;
  int32_t graphics = kUnitialized;
  int32_t compute = kUnitialized;
  int32_t transfer = kUnitialized;
  int32_t present = kUnitialized;
};

class VulkanPhysicalDevice : boost::noncopyable {
 public:
  explicit VulkanPhysicalDevice(const VkPhysicalDevice device,
                                const VkSurfaceKHR surface);
  VulkanPhysicalDevice() = delete;
  ~VulkanPhysicalDevice() = default;

  // Identifiers and feature support
  const VkPhysicalDevice getHandle() const { return vk_physical_device_; }
  const heavyai::UUID& getUUID() const { return uuid_; }

  std::string getName() const { return {properties_.base.deviceName}; }
  DeviceType getType() const { return properties_.type; }
  DeviceVendor getVendor() const { return properties_.vendor; }
  uint32_t getApiVersion() const { return properties_.base.apiVersion; }
  uint32_t getDriverVersion() const { return properties_.base.driverVersion; }
  const VkPhysicalDeviceFeatures& getBaseFeatures() const {
    return properties_.device_features_2.features;
  }
  const void* getExtensionFeatures(const VkStructureType sType) const;

  const DeviceLimits& getLimits() const { return limits_; }
  const VkPhysicalDeviceSubgroupProperties& getSubgroupProps() const {
    return properties_.subgroup_properties;
  }
  const VkPhysicalDeviceMeshShaderPropertiesNV& getMeshShaderProps() const {
    return properties_.mesh_shader_props_nv;
  }
  bool supportsExtension(const std::string& extension);
  bool supportsExtensions(const CStrVector& required_extensions) const;
  DeviceCapabilityBits getCapabilityBits() const { return capability_bits_; }

  // Supported queue families
  const QueueFamilyIndices& getQueueFamilyIndices() const {
    return queue_family_indices_;
  }

  // Get current memory utilization for all memory heaps
  VkPhysicalDeviceMemoryBudgetPropertiesEXT queryMemoryBudget();

  // Image format support
  VkFormatProperties getFormatProperties(VkFormat format) const;

  // Detailed logging
  std::stringstream buildLog(bool do_log_queue_families, bool do_log_memory_props) const;

 private:
  VkPhysicalDevice vk_physical_device_;
  heavyai::UUID uuid_;
  heavyai::UUID driver_uuid_;

  // extensions
  bool are_extensions_enumerated_;
  std::vector<VkExtensionProperties> available_extensions_;
  DeviceCapabilityBits capability_bits_;
  DeviceLimits limits_;

  // queue families
  std::vector<VkQueueFamilyProperties> queue_family_props_;
  QueueFamilyIndices queue_family_indices_;

  // features and properties
  struct {
    // General properties and features
    VkPhysicalDeviceProperties base;

    // Base features
    VkPhysicalDeviceFeatures2 device_features_2;

    // Extension features
    VkPhysicalDeviceUniformBufferStandardLayoutFeatures
        uniform_buffer_standard_layout_features;
    VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures
        shader_subgroup_extended_types_features;
    VkPhysicalDeviceShaderAtomicInt64Features shader_atomic_int64_features;
    VkPhysicalDeviceShaderDrawParametersFeatures shader_draw_features;

    DeviceType type;
    DeviceVendor vendor;

    // Extended properties of interest
    VkPhysicalDeviceIDProperties id_props;
    VkPhysicalDeviceMaintenance3Properties maintenance3;
    VkPhysicalDeviceDriverProperties driver_properties;
    VkPhysicalDeviceSubgroupProperties subgroup_properties;

    // External API support
    VkExternalBufferProperties external_vertex_or_storage_buffer_props;
    VkExternalMemoryFeatureFlags external_image_feature_flags;

    // NVidia extensions
    VkPhysicalDeviceMeshShaderPropertiesNV mesh_shader_props_nv;
  } properties_;

  void findQueueFamilies(const VkSurfaceKHR surface);

  void queryExtensionSupport();
  void queryExternalObjectSupport();
  bool supportsQueueFamilies() const;
};

}  // namespace gfx
