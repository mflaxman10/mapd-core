#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"

#include <sstream>
#include <unordered_map>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/ResourceManager.h"

namespace gfx {

void handle_vulkan_error(VkResult result,
                         std::string_view msg,
                         const char* file,
                         int line) {
  std::stringstream ss;
  ss << msg << ": Vulkan Error: " << vulkan_result_to_string(result) << " - " << file
     << ":" << line;
  if (result == VK_ERROR_OUT_OF_DEVICE_MEMORY) {
    throw OutOfGpuMemoryError(ss.str());
  } else {
    THROW_RUNTIME_EX(ss.str());
  }
}

void check_vulkan_oom(VkResult result,
                      std::string_view msg,
                      std::string_view resource_name,
                      uint64_t size,
                      const DeviceContext& device,
                      std::optional<LoggingCallback> callback,
                      const char* file,
                      int line) {
  std::stringstream exception_ss;
  exception_ss << msg << ": Vulkan Error: " << vulkan_result_to_string(result) << " - "
               << file << ":" << line;
  if (result == VK_ERROR_OUT_OF_DEVICE_MEMORY) {
    std::stringstream log_ss;
    // Log current render memory state
    log_ss << "Out of device memory error allocating " << size << " bytes on GPU "
           << device.getGpuId();
    log_ss << "\nResource: \"" << resource_name << "\"";
    log_ss << "\n\n";
    device.logMemoryBudgetInfo(log_ss);
    log_ss << "\n";
    device.getResourceManager().logMemorySummary(log_ss);
    if (callback) {
      log_ss << "\n";
      (*callback)(log_ss);
    }
    LOG(ERROR) << log_ss.str();

    throw OutOfGpuMemoryError(exception_ss.str());
  } else {
    THROW_RUNTIME_EX(exception_ss.str());
  }
}

// clang-format off
static std::unordered_map<VkResult, std::string_view> g_result_to_string_map = {
    // Status codes
    {VK_SUCCESS, "VK_SUCCESS"},
    {VK_NOT_READY, "VK_NOT_READY"},
    {VK_TIMEOUT, "VK_TIMEOUT"},
    {VK_EVENT_SET, "VK_EVENT_SET"},
    {VK_EVENT_RESET, "VK_EVENT_RESET"},
    {VK_INCOMPLETE, "VK_INCOMPLETE"},

    // Error codes
    {VK_ERROR_OUT_OF_HOST_MEMORY, "VK_ERROR_OUT_OF_HOST_MEMORY"},
    {VK_ERROR_OUT_OF_DEVICE_MEMORY, "VK_ERROR_OUT_OF_DEVICE_MEMORY"},
    {VK_ERROR_INITIALIZATION_FAILED, "VK_ERROR_INITIALIZATION_FAILED"},
    {VK_ERROR_DEVICE_LOST, "VK_ERROR_DEVICE_LOST"},
    {VK_ERROR_MEMORY_MAP_FAILED, "VK_ERROR_MEMORY_MAP_FAILED"},
    {VK_ERROR_LAYER_NOT_PRESENT, "VK_ERROR_LAYER_NOT_PRESENT"},
    {VK_ERROR_EXTENSION_NOT_PRESENT, "VK_ERROR_EXTENSION_NOT_PRESENT"},
    {VK_ERROR_FEATURE_NOT_PRESENT, "VK_ERROR_FEATURE_NOT_PRESENT"},
    {VK_ERROR_INCOMPATIBLE_DRIVER, "VK_ERROR_INCOMPATIBLE_DRIVER"},
    {VK_ERROR_TOO_MANY_OBJECTS, "VK_ERROR_TOO_MANY_OBJECTS"},
    {VK_ERROR_FORMAT_NOT_SUPPORTED, "VK_ERROR_FORMAT_NOT_SUPPORTED"},
    {VK_ERROR_FRAGMENTED_POOL, "VK_ERROR_FRAGMENTED_POOL"},
    {VK_ERROR_OUT_OF_POOL_MEMORY, "VK_ERROR_OUT_OF_POOL_MEMORY"},
    {VK_ERROR_INVALID_EXTERNAL_HANDLE, "VK_ERROR_INVALID_EXTERNAL_HANDLE"},
    {VK_ERROR_SURFACE_LOST_KHR, "VK_ERROR_SURFACE_LOST_KHR"},
    {VK_ERROR_NATIVE_WINDOW_IN_USE_KHR, "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR"},
    {VK_SUBOPTIMAL_KHR, "VK_SUBOPTIMAL_KHR"},
    {VK_ERROR_OUT_OF_DATE_KHR, "VK_ERROR_OUT_OF_DATE_KHR"},
    {VK_ERROR_INCOMPATIBLE_DISPLAY_KHR, "VK_ERROR_INCOMPATIBLE_DISPLAY_KHR"},
    {VK_ERROR_VALIDATION_FAILED_EXT, "VK_ERROR_VALIDATION_FAILED_EXT"},
    {VK_ERROR_INVALID_SHADER_NV, "VK_ERROR_INVALID_SHADER_NV"},
    {VK_ERROR_NOT_PERMITTED_EXT, "VK_ERROR_NOT_PERMITTED_EXT"},
    {VK_ERROR_UNKNOWN, "VK_ERROR_UNKNOWN"},
    {VK_ERROR_FRAGMENTATION, "VK_ERROR_FRAGMENTATION"},
    {VK_ERROR_INVALID_OPAQUE_CAPTURE_ADDRESS, "VK_ERROR_INVALID_OPAQUE_CAPTURE_ADDRESS"},
#if (VK_HEADER_VERSION < 140)
    {VK_ERROR_INCOMPATIBLE_VERSION_KHR, "VK_ERROR_INCOMPATIBLE_VERSION_KHR"},
#endif
    {VK_THREAD_IDLE_KHR, "VK_THREAD_IDLE_KHR"},
    {VK_THREAD_DONE_KHR, "VK_THREAD_DONE_KHR"},
    {VK_OPERATION_DEFERRED_KHR, "VK_OPERATION_DEFERRED_KHR"},
    {VK_OPERATION_NOT_DEFERRED_KHR, "VK_OPERATION_NOT_DEFERRED_KHR"},
    {VK_ERROR_PIPELINE_COMPILE_REQUIRED_EXT, "VK_ERROR_PIPELINE_COMPILE_REQUIRED_EXT"},
    {VK_ERROR_INVALID_DEVICE_ADDRESS_EXT, "VK_ERROR_INVALID_DEVICE_ADDRESS_EXT"}};
// clang-format on

std::string_view vulkan_result_to_string(VkResult result) {
  if (auto const& rtn = g_result_to_string_map.find(result);
      rtn != g_result_to_string_map.end()) {
    return rtn->second;
  } else {
    constexpr std::string_view unknown_result("Unrecognized Vulkan Error");
    return unknown_result;
  }
}

// clang-format off
static std::unordered_map<VkObjectType, std::string_view> g_vk_object_type_to_string_map =
    {{VK_OBJECT_TYPE_UNKNOWN, "UNKNOWN"},
     {VK_OBJECT_TYPE_INSTANCE, "Instance"},
     {VK_OBJECT_TYPE_PHYSICAL_DEVICE, "PhysicalDevice"},
     {VK_OBJECT_TYPE_DEVICE, "Device"},
     {VK_OBJECT_TYPE_QUEUE, "Queue"},
     {VK_OBJECT_TYPE_SEMAPHORE, "Semaphore"},
     {VK_OBJECT_TYPE_COMMAND_BUFFER, "CommandBuffer"},
     {VK_OBJECT_TYPE_FENCE, "Fence"},
     {VK_OBJECT_TYPE_DEVICE_MEMORY, "DeviceMemory"},
     {VK_OBJECT_TYPE_BUFFER, "Buffer"},
     {VK_OBJECT_TYPE_IMAGE, "Image"},
     {VK_OBJECT_TYPE_EVENT, "Event"},
     {VK_OBJECT_TYPE_QUERY_POOL, "QueryPool"},
     {VK_OBJECT_TYPE_BUFFER_VIEW, "BufferView"},
     {VK_OBJECT_TYPE_IMAGE_VIEW, "ImageView"},
     {VK_OBJECT_TYPE_SHADER_MODULE, "ShaderModule"},
     {VK_OBJECT_TYPE_PIPELINE_CACHE, "PipelineCache"},
     {VK_OBJECT_TYPE_PIPELINE_LAYOUT, "PipelineLayout"},
     {VK_OBJECT_TYPE_RENDER_PASS, "RenderPass"},
     {VK_OBJECT_TYPE_PIPELINE, "Pipeline"},
     {VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT, "DescriptorSetLayout"},
     {VK_OBJECT_TYPE_SAMPLER, "Sampler"},
     {VK_OBJECT_TYPE_DESCRIPTOR_POOL, "DescriptorPool"},
     {VK_OBJECT_TYPE_DESCRIPTOR_SET, "DescriptorSet"},
     {VK_OBJECT_TYPE_FRAMEBUFFER, "Framebuffer"},
     {VK_OBJECT_TYPE_COMMAND_POOL, "CommandPool"},
     {VK_OBJECT_TYPE_SAMPLER_YCBCR_CONVERSION, "SamplerYCbCrConversion"},
     {VK_OBJECT_TYPE_DESCRIPTOR_UPDATE_TEMPLATE, "DescriptorUpdateTemplate"},
     {VK_OBJECT_TYPE_SURFACE_KHR, "SurfaceKHR"},
     {VK_OBJECT_TYPE_SWAPCHAIN_KHR, "SwapchainKHR"},
     {VK_OBJECT_TYPE_DISPLAY_KHR, "DisplayKHR"},
     {VK_OBJECT_TYPE_DISPLAY_MODE_KHR, "DisplayModeKHR"},
     {VK_OBJECT_TYPE_DEBUG_REPORT_CALLBACK_EXT, "DebugReportCallbackEXT"},
     {VK_OBJECT_TYPE_DEBUG_UTILS_MESSENGER_EXT, "DebugUtilsMessengerEXT"},
     {VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR, "AccelerationStructureKHR"},
     {VK_OBJECT_TYPE_VALIDATION_CACHE_EXT, "ValidationCacheEXT"},
     {VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_NV, "AccelerationStructureNV"},
     {VK_OBJECT_TYPE_PERFORMANCE_CONFIGURATION_INTEL, "PerformanceConfigurationIntel"},
     {VK_OBJECT_TYPE_DEFERRED_OPERATION_KHR, "DeferredOperation"},
     {VK_OBJECT_TYPE_INDIRECT_COMMANDS_LAYOUT_NV, "IndirectCommandsLayoutNV"},
     {VK_OBJECT_TYPE_PRIVATE_DATA_SLOT_EXT, "PrivateDataSlotEXT"}};
// clang-format on

std::string_view vulkan_object_type_to_str(VkObjectType type) {
  if (auto const& rtn = g_vk_object_type_to_string_map.find(type);
      rtn != g_vk_object_type_to_string_map.end()) {
    return rtn->second;
  }
  CHECK(false) << "Unsupported VkObjectType";
  return "unknown_type";
}

}  // namespace gfx
