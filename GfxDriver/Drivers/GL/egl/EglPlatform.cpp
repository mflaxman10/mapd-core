#include "GfxDriver/Drivers/GL/egl/EglPlatform.h"

#include <algorithm>
#include <functional>

#include <glbinding/Binding.h>
#include <glbinding/gl/gl.h>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"  // for ENABLE_GL_MESH_SHADER_SUPPORT
#include "GfxDriver/Drivers/GL/egl/EglContext.h"
#include "GfxDriver/Drivers/GL/egl/EglError.h"
#include "GfxDriver/RenderDoc/RenderDoc.h"
#include "GfxDriver/RenderError.h"
#include "Shared/scope.h"

namespace gfx {
namespace GL {

namespace {

DeviceVendor get_device_vendor_from_gl_vendor_string() {
  // NOTE: this is a temporary way to determine the vendor of the current device. We're
  // doing it here at the GL layer since there's some documentation as to possible values
  // for vendor strings here:
  // https://feedback.wildfiregames.com/report/opengl/feature/GL_VENDOR This would
  // probably be better done at the egl layer but there isn't a similar egl resource for
  // available values for EGL_VENDOR. So we'd have to add new strings as we encounter
  // them or just do a regex looking for the known baseline vendor names in the hope
  // that's decent coverage. The above resource felt more official to use for now.
  const char* vendor_str = (const char*)CHECK_GL_ERROR(gl::glGetString(gl::GL_VENDOR));

  if (vendor_str) {
    if (std::strcmp(vendor_str, "NVIDIA Corporation") == 0) {
      return DeviceVendor::kNvidia;
    } else if (std::strncmp(vendor_str, "Intel", 5) == 0) {
      return DeviceVendor::kIntel;
    } else if (std::strcmp(vendor_str, "ATI Technologies Inc.") == 0) {
      return DeviceVendor::kAMD;
    }

    LOG(DEBUG2) << "Could not find a supported vendor with GL_VENDOR = \"" << vendor_str
                << "\"";
  }
  return DeviceVendor::kOther;
}

}  // namespace

//
// EglPlatform
//
EglPlatform::EglPlatform(bool allow_egl_release_thread)
    : allow_egl_release_thread_{allow_egl_release_thread} {
  LOG_IF(WARNING, !allow_egl_release_thread_) << "Calls to eglReleaseThread disabled";
  extension_funcs_.eglQueryDevicesEXT =
      (PFNEGLQUERYDEVICESEXTPROC)eglGetProcAddress("eglQueryDevicesEXT");
  extension_funcs_.eglGetPlatformDisplayEXT =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  extension_funcs_.eglQueryDeviceAttribEXT =
      (PFNEGLQUERYDEVICEATTRIBEXTPROC)eglGetProcAddress("eglQueryDeviceAttribEXT");

  RUNTIME_EX_ASSERT(extension_funcs_.eglQueryDevicesEXT,
                    "Required Egl extension function \'eglQueryDevicesEXT\' not found.");
  RUNTIME_EX_ASSERT(
      extension_funcs_.eglGetPlatformDisplayEXT,
      "Required Egl extension function \'eglGetPlatformDisplayEXT\' not found.");
#ifdef HAVE_CUDA
  // Only needed to get the Cuda handle, and not supported by Mesa
  RUNTIME_EX_ASSERT(
      extension_funcs_.eglQueryDeviceAttribEXT,
      "Required Egl extension function \'eglQueryDeviceAttribEXT\' not found.");
#endif
}

EglPlatform::~EglPlatform() {
  for (auto& info : device_infos_) {
    destroyEglContext(info);
  }
}

namespace {
std::vector<EGLint> get_egl_config_attributes(EGLDisplay dpy) {
  // NOTE(scb): These attributes could just be stuffed into a constexpr array. Since we
  // may want change color bitdepth soon, I'm leaving this as a callable function for now
  // (runtime cost is irrelevant)
  std::vector<EGLint> attributes;

  // only supporting opengl
  attributes.push_back(EGL_RENDERABLE_TYPE);
  attributes.push_back(EGL_OPENGL_BIT);

  // Pbuffer surfaces only
  attributes.push_back(EGL_SURFACE_TYPE);
  attributes.push_back(EGL_PBUFFER_BIT);

  // handles set up attributes for the color and ancillary buffers
  attributes.push_back(EGL_COLOR_BUFFER_TYPE);
  attributes.push_back(EGL_RGB_BUFFER);

  int32_t color_size = 8;
  attributes.push_back(EGL_RED_SIZE);
  attributes.push_back(color_size);
  attributes.push_back(EGL_GREEN_SIZE);
  attributes.push_back(color_size);
  attributes.push_back(EGL_BLUE_SIZE);
  attributes.push_back(color_size);

  // the attribute list needs to always end with None
  attributes.push_back(EGL_NONE);
  return attributes;
}
}  // namespace

bool EglPlatform::createEglContext(EglDeviceInfo& info,
                                   const EGLint config_attribs[]) const {
  if (info.display == EGL_NO_DISPLAY) {
    info.display = extension_funcs_.eglGetPlatformDisplayEXT(
        EGL_PLATFORM_DEVICE_EXT, info.device, 0);
  }

  // We need to query for EGL_CUDA_DEVICE_NV first. If Mesa is installed and active, it
  // will present bogus displays that will log warnings to stderr if eglInitialize is
  // called on them. The EGL_CUDA_DEVICE_NV appears to be the only query we can use that
  // will filter them out. This is fine for the moment since we only render on Cuda GPUs,
  // but it won't work when we resurrect iGPU rendering. The Mesa warnings are complaining
  // that software rendering is forced (in Mesa), but the eglDisplay is configured for
  // hardware rendering. I suspect these are the nvidia gpus wrapped in Mesa's Egl layer
  if (info.display != EGL_NO_DISPLAY) {
#ifdef HAVE_CUDA
    if (extension_funcs_.eglQueryDeviceAttribEXT(
            info.device, EGL_CUDA_DEVICE_NV, &info.cuda_handle) != EGL_TRUE) {
      LOG(DEBUG2) << "EglDevice is not cuda capable - skipping";
      return false;
    }
#endif

    EGLint major, minor;
    CHECK_EGL_ERROR(eglInitialize(info.display, &major, &minor));

#if 0
    // Vendor string filtering. Not great, and only works after eglInitialize is called which Mesa doesn't like
    const char* c_name = eglQueryString(info.display, EGL_VENDOR);
    if (c_name) {
      std::string vendor_name(c_name);
      if (vendor_name.compare("NVIDIA") != 0) {
        return false;
      }
    } else {
      // No vendor string, skip it
      return false;
    }
#endif

    // EGLConfig
    EGLint num_configs;
    // Check if any configs are available before attempting to retrieve them.
    EGLBoolean rtn = CHECK_EGL_ERROR(
        eglChooseConfig(info.display, config_attribs, nullptr, 0, &num_configs));
    if (rtn == EGL_FALSE || num_configs == 0) {
      return false;
    }

    // Just take the first configuration offered
    rtn = CHECK_EGL_ERROR(
        eglChooseConfig(info.display, config_attribs, &info.config, 1, &num_configs));
    RUNTIME_EX_ASSERT(rtn == EGL_TRUE, "Error trying to choose an EGL config.");

    // EGLSurface
    if (info.surface == EGL_NO_SURFACE) {
      // Surface defaults to 0x0 buffer. We lazily size the framebuffer in the renderer
      // as render requests are processed.
      info.surface =
          CHECK_EGL_ERROR(eglCreatePbufferSurface(info.display, info.config, nullptr));
    }
    std::vector<EGLint> ctx_attributes;
    // Request an OpenGL 4.6 context (we may not get one)
    ctx_attributes.push_back(EGL_CONTEXT_MAJOR_VERSION);
    ctx_attributes.push_back(4);
    ctx_attributes.push_back(EGL_CONTEXT_MINOR_VERSION);
    ctx_attributes.push_back(6);

    // close the attribute list
    ctx_attributes.push_back(EGL_NONE);

    // EGLContext
    eglBindAPI(EGL_OPENGL_API);
    info.context = CHECK_EGL_ERROR(eglCreateContext(
        info.display, info.config, EGL_NO_CONTEXT, ctx_attributes.data()));

    glbinding::Binding::initialize(eglGetProcAddress, false);
    return true;
  } else {
    // No EGLDisplay for EGLDevice - not a GPU
    return false;
  }
}

void EglPlatform::maybeReleaseEglThread() const {
  if (!allow_egl_release_thread_) {
    // docker hack
    return;
  }
  // If all EglDisplays have been destroyed, then release the thread locals
  for (auto const& info : device_infos_) {
    if (info.display != EGL_NO_DISPLAY) {
      // We have a display still, so return without releasing
      return;
    }
  }
  eglReleaseThread();
}

void EglPlatform::destroyEglContext(EglDeviceInfo& info) const {
  // Initialize flags for end of function result reporting. We don't want to throw in this
  // function since we may be unwinding from another throw elsewhere or in the destructor
  // loop and need to continue shutting down as much as possible. Initialize these to true
  // for cases where a device was only partially initialized (This occurs naturally during
  // device enumeration when we encounter non-gpu EGLDevices)
  EGLBoolean context_result = EGL_TRUE;
  EGLBoolean surface_result = EGL_TRUE;
  EGLBoolean display_result = EGL_TRUE;
  ScopeGuard check_result =
      [this, &info, &context_result, &surface_result, &display_result] {
        // TODO(scb): error?
        LOG_IF(WARNING, context_result != EGL_TRUE) << "Failed to destroy EGLContext.";
        LOG_IF(WARNING, surface_result != EGL_TRUE) << "Failed to destroy EGLSurface.";
        LOG_IF(WARNING, display_result != EGL_TRUE) << "Failed to terminate EGLDisplay.";

        info.context = EGL_NO_CONTEXT;
        info.surface = EGL_NO_SURFACE;
        info.display = EGL_NO_DISPLAY;

        // Check if this was the last device, if so release egl thread locals
        this->maybeReleaseEglThread();
      };

  if (info.display) {
    eglMakeCurrent(info.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  }
  if (info.context != EGL_NO_CONTEXT) {
    if (info.context == eglGetCurrentContext()) {
      glbinding::Binding::releaseCurrentContext();
      eglMakeCurrent(info.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }
    context_result = eglDestroyContext(info.display, info.context);
  }
  if (info.surface != EGL_NO_SURFACE) {
    surface_result = eglDestroySurface(info.display, info.surface);
  }
  if (info.display != EGL_NO_DISPLAY) {
    display_result = eglTerminate(info.display);
  }
}

#define USE_CUDA_ID 1
void EglPlatform::enumerateDevices(const OpenGLDriver& driver,
                                   EglOnFirstDeviceCB on_first_device_cb) {
  std::vector<EGLDeviceEXT> egl_devices;
  EGLint num_devices;

  extension_funcs_.eglQueryDevicesEXT(0, nullptr, &num_devices);
  egl_devices.resize(num_devices);
  extension_funcs_.eglQueryDevicesEXT(num_devices, egl_devices.data(), &num_devices);

  bool have_api_versions = false;
#if !USE_CUDA_ID
  EGLAttrib gpu_id = 0;  // used in no cuda builds
#endif
  for (auto egl_device : egl_devices) {
    EglDeviceInfo info{.device = egl_device};
    // Just use a scope guard to handle cleanup, since we're guaranteed to end up with
    // partial info objects. This keeps control flow cleaner and ensures nothing is left
    // dangling.
    ScopeGuard const context_guard = [this, &info] { destroyEglContext(info); };

    if (createEglContext(info, get_egl_config_attributes(info.display).data())) {
      CHECK_EGL_ERROR(
          eglMakeCurrent(info.display, info.surface, info.surface, info.context));

      glbinding::Binding::useCurrentContext();

      // NOTE: We need to do these version checks before attempting to query for
      // additional information about the device, but we also only want to use information
      // for devices we support. On Linux it isn't possible to have more than one graphics
      // ICD active at a time (all hail PrimeSelect or something), so we're only ever
      // going to see one driver in this code. Even with the new per application prime
      // offloading that's in beta, the server will still only ever see one ICD, so we
      // should be good. IF the time comes when it's possible to "see" both the nvidia
      // driver and the iGpu driver this code will technically be incorrect. Of course any
      // driver released in the past 2 years from any vendor reports Egl 1.5 and
      // OpenGL 4.6 so it's all kind of moot.
      if (!have_api_versions) {
        // Call eglInitialize again so we can validate the api version. This call simply
        // returns the version if the EGLDisplay is already initialized.
        EGLint major, minor;
        CHECK_EGL_ERROR(eglInitialize(info.display, &major, &minor));
        // Check Egl version >= 1.5
        RUNTIME_EX_ASSERT(
            major >= 1 && minor >= 5,
            "EGL version earlier than 1.5 are not supported. Current EGL version: " +
                std::to_string(major) + "." + std::to_string(minor));

        LOG(INFO) << "EGL Version: " << major << "." << minor;

        if (on_first_device_cb) {
          // let OpenGLDriver query for version and extension information
          on_first_device_cb();
        }
        have_api_versions = true;
      }

      if (driver.queryCapability(DriverCapability::kDeviceUUID)) {
        gl::GLint num_uuids = 0;
        CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_NUM_DEVICE_UUIDS_EXT, &num_uuids));
        LOG_IF(WARNING, num_uuids > 1)
            << "Linked GPUs are not currently supported for rendering";
        LOG_IF(DEBUG1, num_uuids == 0) << "Unable to get UUID for EglDevice, skipping.";

        if (num_uuids == 1) {
          CHECK_GL_ERROR(
              gl::glGetUnsignedBytevEXT(gl::GL_DEVICE_UUID_EXT, info.uuid.data()));
          // Cuda Id checks.
        }
      }

      //
      // capture limits
      //
      gl::GLint value = 0;
      CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &value));
      info.limits.uniform_buffer_alignment = static_cast<uint32_t>(value);
      value = 0;
      CHECK_GL_ERROR(
          gl::glGetIntegerv(gl::GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &value));
      info.limits.shader_storage_buffer_alignment = static_cast<uint32_t>(value);
      value = 0;
      CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_MAX_UNIFORM_BLOCK_SIZE, &value));
      info.limits.max_uniform_buffer_size = static_cast<uint64_t>(value);
      value = 0;
      CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &value));
      info.limits.max_shader_storage_buffer_size = static_cast<uint64_t>(value);
      RUNTIME_EX_ASSERT(
          info.limits.areValid(),
          "Failed to get valid Device Limits for EglDevice " + to_string(info.uuid));

#if ENABLE_GL_MESH_SHADER_SUPPORT
      // clang-format off
      if (driver.queryCapability(DriverCapability::kMeshShaders)) {
        CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_MAX_DRAW_MESH_TASKS_COUNT_NV, &value));
        info.limits.max_draw_mesh_tasks_count = static_cast<uint32_t>(value);
        CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_MAX_MESH_OUTPUT_VERTICES_NV, &value));
        info.limits.mesh_max_output_vertices = static_cast<uint32_t>(value);
        CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_MAX_MESH_OUTPUT_PRIMITIVES_NV, &value));
        info.limits.mesh_max_output_primitives = static_cast<uint32_t>(value);
        CHECK_GL_ERROR(gl::glGetIntegeri_v(gl::GL_MAX_MESH_WORK_GROUP_SIZE_NV, 0, &value));
        info.limits.mesh_max_workgroup_size = static_cast<uint32_t>(value);
        CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_MAX_MESH_TOTAL_MEMORY_SIZE_NV, &value));
        info.limits.mesh_max_total_memory_size = static_cast<uint32_t>(value);
        CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_MESH_OUTPUT_PER_VERTEX_GRANULARITY_NV, &value));
        info.limits.mesh_output_per_vertex_granularity = static_cast<uint32_t>(value);
        CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_MESH_OUTPUT_PER_PRIMITIVE_GRANULARITY_NV, &value));
        info.limits.mesh_output_per_primitive_granularity = static_cast<uint32_t>(value);
        CHECK_GL_ERROR(gl::glGetIntegeri_v(gl::GL_MAX_TASK_WORK_GROUP_SIZE_NV, 0, &value));
        info.limits.task_max_workgroup_size = static_cast<uint32_t>(value);
        CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_MAX_TASK_OUTPUT_COUNT_NV, &value));
        info.limits.task_max_output_size = static_cast<uint32_t>(value);
        CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_MAX_TASK_TOTAL_MEMORY_SIZE_NV, &value));
        info.limits.task_max_total_memory_size = static_cast<uint32_t>(value);
      }
      // clang-format on
#endif  // ENABLE_GL_MESH_SHADERS

      // capture vendor
      info.device_vendor = get_device_vendor_from_gl_vendor_string();

#if USE_CUDA_ID
      // Check if the device is cuda enabled. In cases where the the
      // CUDA_VISIBLE_DEVICES environment variable has excluded a GPU:
      // - the EGL_BAD_ATTRIBUTE error state will be set
      // - eglQueryDeviceAttribEXT will return EGL_FALSE
      // We can safely ignore that specific error and just check the returned
      // EGLBoolean. If the function returns EGL_FALSE and EGL_BAD_ATTRIBUTE is not set
      // check for any other errors to be safe
      if (extension_funcs_.eglQueryDeviceAttribEXT(
              egl_device, EGL_CUDA_DEVICE_NV, &info.cuda_handle) == EGL_TRUE) {
        device_infos_.push_back(
            {.device = info.device, .uuid = info.uuid, .cuda_handle = info.cuda_handle});
        device_infos_.back().limits = info.limits;
      } else {
        if (auto const err = eglGetError(); err == EGL_BAD_ATTRIBUTE) {
          LOG(INFO) << "EglDevice " << info.uuid
                    << " is not Cuda capable, likely due to use of the "
                       "CUDA_VISIBLE_DEVICES environment variable.";
        } else {
          // Ensure no actual EGL error occured
          checkEGLError("eglQueryDeviceAttribEXT", __FILE__, __LINE__);
        }
      }
#else   // USE_CUDA_ID
      device_infos_.push_back(
          {.device = info.device, .uuid = info.uuid, .cuda_handle = gpu_id++});
      device_infos_.back().limits = info.limits;
#endif  // USE_CUDA_ID
    }
  }
#if USE_CUDA_ID
  // sort by cuda id
  std::sort(device_infos_.begin(),
            device_infos_.end(),
            [](const EglDeviceInfo& a, const EglDeviceInfo& b) {
              return a.cuda_handle < b.cuda_handle;
            });
#endif

  LOG(INFO) << "Found " << device_infos_.size() << " valid Egl devices";
  for (auto const& device : device_infos_) {
    LOG(INFO) << "Cuda ID: " << device.cuda_handle << "  UUID: " << device.uuid;
  }
}

uint32_t EglPlatform::getNumGpus() const {
  return static_cast<uint32_t>(device_infos_.size());
}

std::vector<omnisci::UUID> EglPlatform::getUUIDs() const {
  std::vector<omnisci::UUID> ids;
  for (auto const& device : device_infos_) {
    ids.emplace_back(device.uuid);
  }
  return ids;
}

namespace {
inline std::string to_string(const EglDeviceInfo& info) {
  std::stringstream ss;
  ss << "Cuda ID: " << info.cuda_handle << " UUID: " << info.uuid;
  return ss.str();
}
}  // namespace

DeviceContextUqPtr EglPlatform::createDeviceContext(const BaseDriver& driver,
                                                    const omnisci::UUID& uuid,
                                                    const DeviceId gpu_id) {
  std::function<bool(const EglDeviceInfo&)> predicate;
  if (driver.queryCapability(DriverCapability::kDeviceUUID)) {
    predicate = [&](const EglDeviceInfo& info) { return info.uuid == uuid; };
  } else {
    predicate = [&](const EglDeviceInfo& info) { return info.cuda_handle == gpu_id; };
  }

  auto device_itr = std::find_if(device_infos_.begin(), device_infos_.end(), predicate);

  RUNTIME_EX_ASSERT(device_itr != device_infos_.end(), "Failed to find EglDeviceInfo");
  RUNTIME_EX_ASSERT(device_itr->context == EGL_NO_CONTEXT,
                    "Attempted to create EglContext when one already exists for device " +
                        to_string(*device_itr));

  auto config_attributes = get_egl_config_attributes(device_itr->display);
  createEglContext(*device_itr, config_attributes.data());

  auto egl_context = std::make_unique<EglContext>(driver, *this, *device_itr);
#ifndef NDEBUG
  // For debug builds, register a before callback to ensure a context has been set.
  // This is required since gl function will fail silently with no error state
  // if no context is active.
  glbinding::Binding::setBeforeCallback([](const glbinding::FunctionCall&) {
    CHECK(eglGetCurrentContext())
        << "Attempting to call an OpenGL function with no active context";
  });
  glbinding::Binding::addCallbackMask(glbinding::CallbackMask::Before);
#endif

  RUNTIME_EX_ASSERT(egl_context,
                    "Failed to create EglContext for device " + to_string(*device_itr));

#if ENABLE_RENDERDOC
  renderdoc::set_gl_device(device_itr->context);
#endif

  return egl_context;
}

}  // namespace GL
}  // namespace gfx
