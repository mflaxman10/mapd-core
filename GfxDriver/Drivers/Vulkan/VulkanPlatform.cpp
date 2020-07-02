#include "GfxDriver/Drivers/Vulkan/VulkanPlatform.h"

#include <dlfcn.h>
#include <set>
#include <sstream>
#include <vector>

#include <vulkan/vulkan.h>

#include "GfxDriver/Drivers/Vulkan/VulkanPlatformUtils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/RenderDoc/RenderDoc.h"
#include "GfxDriver/RenderError.h"

#ifdef NDEBUG
#define USE_VALIDATION_LAYERS 0
#else
#define USE_VALIDATION_LAYERS 1
#endif
// When a validation layer reports an actual error, return true from the layer callback to
// indicate that the Vulkan call being validated should abort. Calls that return a
// VkResult will return VK_ERROR_VALIDATION_FAILED_EXT.
#define FAIL_ON_VALIDATION_ERROR 1

// Any validation message will be treated as an error for both logging and abort
// purposes (even INFO messages). This ensures all validation messages are seen
// in stderr output (usually the terminal), and not just logged
#define TREAT_VALIDATION_MESSAGES_AS_ERRORS 1

// Output all validation messages to std::cerr
#define OUTPUT_VALIDATION_TO_STDERR 0
#if OUTPUT_VALIDATION_TO_STDERR == 1
#include <iostream>
#endif

// mesa-vulkan-drivers use LLVM and will cause a static data startup conflict if
// ICD discovery finds them. Since they are now a 'recommended' install when using
// X, we need to allow-list drivers so the Vulkan loader ignores the mesa drivers.
#define USE_VULKAN_ICD_ALLOWLIST 0

// Filter out Intel (and AMD) GPUs as they may be device 0 in a hybrid system
// TODO: replace with a priority system where we try to pick the right
// gpu, and add config option to control it
// This will filter the ICD (if allowlist is enabled), along with the physical device
// during enumeration
#define ALLOW_ONLY_NVIDIA_GPUS 1

// Log image info (including Vulkan layout) on all contexts on Validation Error
#define LOG_IMAGE_INFO_ON_VALIDATION_ERROR 0

namespace gfx {

//
// Instance extensions
//
static const CStrVector g_req_instance_extensions = {VK_EXT_DEBUG_REPORT_EXTENSION_NAME};
#if USE_VALIDATION_LAYERS
static const CStrVector g_validation_layers = {"VK_LAYER_KHRONOS_validation"};
#endif

//
// Device extensions
//

// Required device extensions
// TODO(scb) make these optional for eg cpu + render build
static const CStrVector g_required_device_extensions = {
    VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
    VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
    VK_KHR_EXTERNAL_SEMAPHORE_EXTENSION_NAME,
    VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
    VK_KHR_SHADER_ATOMIC_INT64_EXTENSION_NAME};

// Struct to pair DeviceCapabilityBit with extensions required to support it
// These are used to enable a capability after support has been detected
struct CapabilityExtensionInfo {
  DeviceCapabilityBits capability_bit;
  CStrVector enable_extensions;
};

// Mesh shader extension info
static CapabilityExtensionInfo g_mesh_shader_capability_extension_info = {
    DeviceCapabilityBits::kMeshShaders,
    {VK_NV_MESH_SHADER_EXTENSION_NAME,
     VK_KHR_SPIRV_1_4_EXTENSION_NAME,
     VK_KHR_SHADER_FLOAT_CONTROLS_EXTENSION_NAME}};

// All CapabilityExtensionInfos
static std::vector<CapabilityExtensionInfo> g_optional_capability_extension_infos = {
    g_mesh_shader_capability_extension_info};

//
// Helper class for setting and automatically restoring process environment variables
//
#if USE_VULKAN_ICD_ALLOWLIST
class EnvVarSetRestore {
 public:
  EnvVarSetRestore() = delete;
  explicit EnvVarSetRestore(const std::string& var_name, const std::string& new_value)
      : restore_str_(var_name) {
    restore_str_ += '=';
    auto cur_value = getenv(const_cast<char*>(var_name.c_str()));
    if (cur_value) {
      restore_str_ += std::string(cur_value);
    }
    new_str_ = var_name + '=' + new_value;
    putenv(const_cast<char*>(new_str_.c_str()));
  }
  ~EnvVarSetRestore() { putenv(const_cast<char*>(restore_str_.c_str())); }

 private:
  std::string new_str_;
  std::string restore_str_;
  std::string cur_value_;
};
#endif  // USE_VULKAN_ICD_ALLOWLIST

//
// VulkanPlatform
//
VulkanPlatform::VulkanPlatform(const BaseDriver& driver)
    : loader_{}
    , layers_{}
    , driver_{driver}
    , vk_instance_{VK_NULL_HANDLE}
    , capability_bits_{0} {
  initLoader();
  createInstance();
}

VulkanPlatform::~VulkanPlatform() {
  destroyInstance();
  shutdownLoader();
}

void VulkanPlatform::initLoader() {
  loader_.handle = dlopen("libvulkan.so.1", RTLD_LAZY | RTLD_LOCAL);
  if (loader_.handle == nullptr) {
    LOG(ERROR) << "Failed to load libvulkan.so.1";
    // TODO(scb): Log should indicate how to install the system vulkan
    // loader (e.g. apt install libvulkan on Ubuntu).
    THROW_RUNTIME_EX("Failed to load libVulkan.");
  }

  // Resolve vkGetInstanceProcAddr from the dynamic library, so we can
  // use it to load the other Instance functions we need.
  loader_.GetInstanceProcAddr =
      (PFN_vkGetInstanceProcAddr)dlsym(loader_.handle, "vkGetInstanceProcAddr");
  RUNTIME_EX_ASSERT(loader_.GetInstanceProcAddr,
                    "Vulkan: Loader does not export vkGetInstanceProcAddr");

  // Check for presence of vkEnumerateInstanceVersion which was not added until Vulkan 1.1
  // We don't bother caching this function pointer as we only call it here.
  auto vkEnumerateInstanceVersion = (PFN_vkEnumerateInstanceVersion)vkGetInstanceProcAddr(
      VK_NULL_HANDLE, "vkEnumerateInstanceVersion");
  if (vkEnumerateInstanceVersion != nullptr) {
    // Log instance API version
    uint32_t api_version = 0;
    CHECK_VKRESULT(vkEnumerateInstanceVersion(&api_version),
                   "Error retrieving Vulkan API version");

    LOG(INFO) << "Vulkan Instance API version: " << VK_VERSION_MAJOR(api_version) << "."
              << VK_VERSION_MINOR(api_version) << "." << VK_VERSION_PATCH(api_version);
  } else {
    // System has a Vulkan 1.0 loader and needs to be updated.
    // TODO(scb): documentation on how to update on common platforms.
    THROW_RUNTIME_EX("System Vulkan loader is not Vulkan 1.1 capable. Please update.")
  }

  // Get function pointer for enumerating Instance extensions
  loader_.EnumerateInstanceExtensionProperties =
      (PFN_vkEnumerateInstanceExtensionProperties)vkGetInstanceProcAddr(
          VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");
  RUNTIME_EX_ASSERT(loader_.EnumerateInstanceExtensionProperties,
                    "Vulkan: Failed to retrieve vkEnumerateInstanceExtensionProperties");
}

void VulkanPlatform::shutdownLoader() {
  if (loader_.handle != nullptr) {
    dlclose(loader_.handle);
    loader_.handle = nullptr;
  }
}

void VulkanPlatform::createInstance() {
  CHECK(vk_instance_ == VK_NULL_HANDLE);

#if USE_VULKAN_ICD_ALLOWLIST
  std::ostringstream icd_paths;
  icd_paths << "/etc/vulkan/icd.d/nvidia_icd.json"
            << ":/etc/vulkan/icd.d/nvidia_icd.x86_64.json"
            << ":/usr/share/vulkan/icd.d/nvidia_icd.json"
            << ":/usr/share/vulkan/icd.d/nvidia_icd.x86_64.json";
#if ALLOW_ONLY_NVIDIA_GPUS == 0
  icd_paths << ":/etc/vulkan/icd.d/intel_icd.x86_64.json"
            << ":/usr/share/vulkan/icd.d/intel_icd.x86_64.json";
#endif  // ALLOW_ONLY_NVIDIA_GPUS
  EnvVarSetRestore icd_names_env_set("VK_ICD_FILENAMES", icd_paths.str().c_str());
#endif  // USE_VULKAN_ICD_ALLOWLIST

  auto app_version = VK_MAKE_VERSION(
      VK_INSTANCE_APP_VERS_MAJOR, VK_INSTANCE_APP_VERS_MINOR, VK_INSTANCE_APP_VERS_PATCH);
  VkApplicationInfo app_info = {};
  app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  // TODO(scb): There is no actual core string for the application name. We need to decide
  // on app name versus engine name as well.
  app_info.pApplicationName = "omnisci_server";
  app_info.applicationVersion = app_version;
  app_info.pEngineName = "omnisci_server";
  app_info.engineVersion = app_version;
  app_info.apiVersion = VK_API_VERSION_1_1;

  VkInstanceCreateInfo create_info = {};
  create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  create_info.pApplicationInfo = &app_info;

  create_info.enabledExtensionCount =
      static_cast<uint32_t>(g_req_instance_extensions.size());
  create_info.ppEnabledExtensionNames = g_req_instance_extensions.data();

#if USE_VALIDATION_LAYERS
  create_info.enabledLayerCount = static_cast<uint32_t>(g_validation_layers.size());
  create_info.ppEnabledLayerNames = g_validation_layers.data();
#endif

  CHECK_VKRESULT(vkCreateInstance(&create_info, nullptr, &vk_instance_),
                 "Error creating Vulkan instance");

  enumerateDevices();

  // Initialize the layer message callback. We always register this in case layers
  // are externally enabled via environment variable or emitted by the loader/driver since
  // we still want to trap and log those messages.
  initLayerDebugCallback();
}

void VulkanPlatform::destroyInstance() {
  if (layers_.callback != nullptr) {
    CHECK(layers_.DestroyDebugReportCallbackEXT);
    layers_.DestroyDebugReportCallbackEXT(vk_instance_, layers_.callback, nullptr);
  }
  all_device_contexts_.clear();

  physical_devices_.clear();
  vkDestroyInstance(vk_instance_, nullptr);
  vk_instance_ = VK_NULL_HANDLE;
}

uint32_t VulkanPlatform::getNumGpus() const {
  return static_cast<uint32_t>(physical_devices_.size());
}

std::vector<omnisci::UUID> VulkanPlatform::getUUIDs() const {
  std::vector<omnisci::UUID> ids;
  for (auto const& device : physical_devices_) {
    ids.emplace_back(device.first);
  }
  return ids;
}

DeviceCapabilityBits VulkanPlatform::getHomogeneousCapabilityBits() const {
  return capability_bits_;
}

// Experimental (unused)
void VulkanPlatform::logDeviceGroups() {
  uint32_t group_count = 0;
  auto result = vkEnumeratePhysicalDeviceGroups(vk_instance_, &group_count, nullptr);
  if (result == VK_SUCCESS && group_count) {
    std::stringstream stream;
    stream << "Found " << group_count << " physical device groups\n";
    std::vector<VkPhysicalDeviceGroupProperties> device_groups(group_count);
    vkEnumeratePhysicalDeviceGroups(vk_instance_, &group_count, device_groups.data());
    for (uint32_t i = 0; i < group_count; ++i) {
      stream << "  group " << i << " : "
             << "device count - " << device_groups[i].physicalDeviceCount << '\n';
    }
    VLOG(1) << stream.str();
  } else {
    VLOG(1) << "No device groups found";
  }
}

void VulkanPlatform::enumerateDevices() {
  CHECK(physical_devices_.empty());
  uint32_t device_count = 0;

  // TODO(scb): PhysicalDeviceGroups
  CHECK_VKRESULT(vkEnumeratePhysicalDevices(vk_instance_, &device_count, nullptr),
                 "Error getting Vulkan device count");
  RUNTIME_EX_ASSERT(device_count > 0, "No Vulkan compatible devices found");

  LOG(INFO) << "Found " << device_count << " Vulkan compatible devices\n";

  std::vector<VkPhysicalDevice> vk_devices(device_count);
  CHECK_VKRESULT(
      vkEnumeratePhysicalDevices(vk_instance_, &device_count, vk_devices.data()),
      "Error enumerating Vulkan devices");

  capability_bits_ = DeviceCapabilityBits::kAll;
  for (auto const& vk_device : vk_devices) {
    auto physical_device = std::make_unique<VulkanPhysicalDevice>(vk_device);
    CHECK(physical_device);
    if (isDeviceSuitable(*physical_device)) {
      auto const& [itr, result] = physical_devices_.try_emplace(
          physical_device->getUUID(), std::move(physical_device));
      if (!result) {
        LOG(ERROR) << "Failed to insert Vulkan physical device into map:\n"
                   << physical_device->buildLog(true, true).str();
      } else {
        LOG(INFO) << "Found usable Vulkan device: " << itr->second->getName();
        VLOG(1) << "Found usable Vulkan device:\n"
                << itr->second->buildLog(true, true).str();
      }
      capability_bits_ &= itr->second->getCapabilityBits();
    } else {
      LOG(INFO) << "Skipping Vulkan device (enable verbose logging for details): "
                << physical_device->getUUID();
      VLOG(1) << "Skipping Vulkan device: "
              << physical_device->buildLog(true, true).str();
    }
  }

  // Ensure at least suitable device was found
  // TODO (scb): should this throw and disable vulkan rendering in the server instead?
  LOG_IF(FATAL, physical_devices_.empty()) << "No suitable Vulkan devices found";

  //
  // Build set of extensions to enable, starting with any required extensions
  //
  enable_extensions_.clear();
  std::set<const char*> unique_extensions(g_required_device_extensions.begin(),
                                          g_required_device_extensions.end());
  // check optional capabilities and add required extensions
  for (auto const& capability_info : g_optional_capability_extension_infos) {
    // Check if all devices support the capability
    if (any_bits_set(capability_info.capability_bit & capability_bits_)) {
      unique_extensions.insert(capability_info.enable_extensions.begin(),
                               capability_info.enable_extensions.end());
    }
  }

  // Build final vector
  enable_extensions_.insert(
      enable_extensions_.end(), unique_extensions.begin(), unique_extensions.end());
}

bool VulkanPlatform::isDeviceSuitable(const VulkanPhysicalDevice& device) const {
  //
  // TODO: check type
  //

  //
  // check vendor and driver revision
  //
  auto driver_version = device.getDriverVersion();
  switch (device.getVendor()) {
    case DeviceVendor::kNvidia: {
      auto [major, minor, patch] = unpack_nvidia_driver_version(driver_version);
      // Just check major number for now
      if (major < 450) {
        LOG(WARNING) << "Incompatible Nvidia driver version. Found " << major << '.'
                     << +minor << '.' << +patch << " but require at least 450.0.0";
        return false;
      }
      break;
    }
    case DeviceVendor::kIntel:
      if (ALLOW_ONLY_NVIDIA_GPUS == 1) {
        LOG(WARNING) << "Intel GPUs are currently not supported for Vulkan rendering";
        return false;
      }
      // TODO: check driver version
      return true;
      break;
    case DeviceVendor::kAMD:
      if (ALLOW_ONLY_NVIDIA_GPUS == 1) {
        LOG(WARNING) << "AMD GPUs are currently not supported for Vulkan rendering";
        return false;
      }
      // TODO: check driver version
      return true;
    case DeviceVendor::kOther:
      LOG(WARNING) << "Unknown Vulkan Device vendor ID for device:\n"
                   << device.buildLog(false, false).str();
      return false;
  }

  //
  // Check API version
  // This is theoretically redundant with the driver version check
  // but play it safe
  //
  static constexpr auto min_api_version = VK_API_VERSION_1_1;
  if (device.getApiVersion() < min_api_version) {
    LOG(WARNING) << "Incompatible Vulkan API version detected. Driver supports "
                 << vulkan_version_to_string(device.getApiVersion())
                 << " but require at least " << vulkan_version_to_string(min_api_version);
    return false;
  }

  // Check for duplicate UUID (frequently occurs with T4 gcp nodes - 9-20-2020)
  // Should be after driver revision since dup IDs could be driver related
  auto const& uuid = device.getUUID();
  if (physical_devices_.count(uuid)) {
    LOG(WARNING) << "Duplicate device UUID found (See verbose log for details): " << uuid;
    return false;
  }

  // Check required features
  {
    auto const& features = device.getFeatures();
    bool all_supported = true;

    auto check_feature = [&](VkBool32 value, std::string_view name) {
      if (!value) {
        all_supported = false;
        LOG(WARNING) << "Device does not support " << name;
      }
    };

    check_feature(features.geometryShader, "geometryShader");
    check_feature(features.multiDrawIndirect, "multiDrawIndirect");
    check_feature(features.largePoints, "largePoints");
    check_feature(features.fragmentStoresAndAtomics, "fragmentStoresAndAtomics");
    check_feature(features.shaderFloat64, "shaderFloat64");
    check_feature(features.shaderInt64, "shaderInt64");
    check_feature(features.independentBlend, "independentBlend");
    check_feature(features.sampleRateShading, "sampleRateShading");

    if (!all_supported) {
      return false;
    }
  }

  // Check required extensions
  if (!device.supportsExtensions(g_required_device_extensions)) {
    LOG(WARNING) << "Required Vulkan device extensions not supported";
    return false;
  }

  return true;
}

DeviceContextUqPtr VulkanPlatform::createDeviceContext(const omnisci::UUID uuid,
                                                       const DeviceId gpu_id) {
  auto const& physical_device_itr = physical_devices_.find(uuid);
  if (physical_device_itr != physical_devices_.end()) {
    auto const& physical_device = *physical_device_itr->second;
    // Create DeviceContext and configure Vulkan logical device
    auto device = std::make_unique<VulkanDeviceContext>(driver_, gpu_id, physical_device);

    // Required features - support must be checked in isDeviceSuitable
    VkPhysicalDeviceFeatures enable_features = {};
    enable_features.geometryShader = VK_TRUE;
    enable_features.multiDrawIndirect = VK_TRUE;
    enable_features.largePoints = VK_TRUE;
    enable_features.fragmentStoresAndAtomics = VK_TRUE;
    enable_features.shaderFloat64 = VK_TRUE;
    enable_features.shaderInt64 = VK_TRUE;
    enable_features.independentBlend = VK_TRUE;
    enable_features.sampleRateShading = VK_TRUE;

    // Optional features
    if (physical_device.getFeatures().pipelineStatisticsQuery) {
      enable_features.pipelineStatisticsQuery = VK_TRUE;
    }

    // Create the VkDevice
    device->createDevice(enable_extensions_, enable_features);

#if ENABLE_RENDERDOC
    renderdoc::set_vulkan_device(vk_instance_);
#endif

    // capture this DC for debug callback
    all_device_contexts_.push_back(device.get());

    return device;
  } else {
    // TODO(scb): More detailed error message?
    THROW_RUNTIME_EX("Unable to find Vulkan device matching requested device UUID.");
    return nullptr;
  }
}

void VulkanPlatform::debugCallback() const {
// invoke required failure behaviour
#if LOG_IMAGE_INFO_ON_VALIDATION_ERROR
  for (auto const* device_context : all_device_contexts_) {
    device_context->getResourceManager().logImageResourceDetails();
  }
#endif
}

int VulkanPlatform::suppress_validation_count_ = 0;

void VulkanPlatform::pushSuppressValidationMessages() {
  suppress_validation_count_++;
}

void VulkanPlatform::popSuppressValidationMessages() {
  CHECK_GT(suppress_validation_count_, 0);
  suppress_validation_count_--;
}

bool VulkanPlatform::areValidationMessagesSuppressed() {
  return suppress_validation_count_ > 0;
}

static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallbackFn(VkDebugReportFlagsEXT flags,
                                                      VkDebugReportObjectTypeEXT objType,
                                                      uint64_t obj,
                                                      size_t location,
                                                      int32_t code,
                                                      const char* layerPrefix,
                                                      const char* msg,
                                                      void* userData) {
  if (VulkanPlatform::areValidationMessagesSuppressed()) {
    return VK_FALSE;
  }

  std::ostringstream logmsg;
  VkBool32 rtn = TREAT_VALIDATION_MESSAGES_AS_ERRORS ? VK_TRUE : VK_FALSE;
  if (flags & VK_DEBUG_REPORT_ERROR_BIT_EXT) {
    logmsg << "ERROR: ";
    if (FAIL_ON_VALIDATION_ERROR) {
      rtn = VK_TRUE;
    }
  } else if (flags & VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT) {
    logmsg << "PERF WARNING: ";
  } else if (flags & VK_DEBUG_REPORT_INFORMATION_BIT_EXT) {
    logmsg << "INFO: ";
  } else if (flags & VK_DEBUG_REPORT_DEBUG_BIT_EXT) {
    logmsg << "DEBUG: ";
  }
  logmsg << "[" << layerPrefix << "] Code " << code << " : " << msg;

  auto logstr = logmsg.str();
  if (rtn == VK_TRUE) {
    LOG(ERROR) << "Vulkan validation layer:";
    LOG(ERROR) << logstr;
  } else {
    LOG(WARNING) << "Vulkan validation layer:";
    LOG(WARNING) << logstr;
  }

#if OUTPUT_VALIDATION_TO_STDERR == 1
  std::cerr << logstr << std::endl;
#endif

  // call platform debug callback
  CHECK(userData);
  auto const* platform = static_cast<VulkanPlatform*>(userData);
  platform->debugCallback();

  return rtn;
}

void VulkanPlatform::initLayerDebugCallback() {
  CHECK(vk_instance_ != VK_NULL_HANDLE);

  layers_.CreateDebugReportCallbackEXT =
      (PFN_vkCreateDebugReportCallbackEXT)vkGetInstanceProcAddr(
          vk_instance_, "vkCreateDebugReportCallbackEXT");
  CHECK(layers_.CreateDebugReportCallbackEXT);

  layers_.DestroyDebugReportCallbackEXT =
      (PFN_vkDestroyDebugReportCallbackEXT)vkGetInstanceProcAddr(
          vk_instance_, "vkDestroyDebugReportCallbackEXT");
  CHECK(layers_.DestroyDebugReportCallbackEXT);

  VkDebugReportCallbackCreateInfoEXT createInfo = {};
  createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT;
  createInfo.flags = VK_DEBUG_REPORT_ERROR_BIT_EXT | VK_DEBUG_REPORT_WARNING_BIT_EXT;
  createInfo.pUserData = this;
  createInfo.pfnCallback = debugCallbackFn;

  CHECK_VKRESULT(layers_.CreateDebugReportCallbackEXT(
                     vk_instance_, &createInfo, nullptr, &layers_.callback),
                 "Failed to create VkDebugReportCallbackEXT");
}

}  // namespace gfx
