#include "GfxDriver/Drivers/GL/OpenGLDriver.h"

#include <array>
#include <iostream>
#include <sstream>

#include <glbinding/Binding.h>
#include <glbinding/gl/extension.h>
#include <glbinding/gl/gl.h>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Drivers/GL/egl/EglPlatform.h"
#include "GfxDriver/RenderDoc/RenderDoc.h"
#include "GfxDriver/TypeGLSL.h"
#include "Shared/scope.h"

using namespace gl;

namespace gfx {
namespace GL {

struct ExtensionCapability {
  DriverCapability capability;
  std::vector<std::string> extensions;
};

// TODO: Decide if we are going to exclusively use UUID pairing with Cuda (dropping
// support for Cuda Id). If so then we can drop the kDeviceUUID capability and move the
// EXT_memory_object extension to the required extensions vector

// clang-format off
static const std::vector<ExtensionCapability> g_extension_capabilities{
    {DriverCapability::kSpirV, {"GL_ARB_gl_spirv", "GL_ARB_spirv_extensions"}},
    {DriverCapability::kDeviceUUID, {"GL_EXT_memory_object"}},
    {DriverCapability::kNoError, {"GL_KHR_no_error"}},
    {DriverCapability::kPipelineStats, {"GL_ARB_pipeline_statistics_query"}},
    {DriverCapability::kShaderAtomicCounter, {"GL_ARB_shader_atomic_counter_ops"}},
    // OpenGL does not provide ability to query further details of external memory support
    // so just lump it all together (we only use external memory for Vulkan, but need the
    // EXT_memory_object extension for UUID support, so may as well tag the other capabilities)
    {DriverCapability::kBufferMemoryExport, {"GL_EXT_memory_object", "GL_EXT_memory_object_fd"}},
    {DriverCapability::kImageMemoryExport, {"GL_EXT_memory_object", "GL_EXT_memory_object_fd"}}
#if ENABLE_GL_MESH_SHADER_SUPPORT
    ,{DriverCapability::kMeshShaders, {"GL_NV_mesh_shader"}}
#endif // ENABLE_GL_MESH_SHADER_SUPPORT
    };
// clang-format on

namespace {
std::vector<std::string> getRequiredExtensions() {
#if ENABLE_RENDERDOC
  // RenderDoc does not support the 64-bit vertex attributes extension yet
  // This will break hit-test renders
  // Warn copiously
  LOG(WARNING) << "RenderDoc enabled. 64-bit Vertex Attribute GL Extension "
                  "disabled. Hit-Test Renders will fail.";
  std::cerr << "RenderDoc enabled. 64-bit Vertex Attribute GL Extension disabled. "
               "Hit-Test Renders will fail."
            << std::endl;
  return {};
#else
  return {"GL_NV_vertex_attrib_integer_64bit",
          "GL_ARB_gl_spirv",
          "GL_ARB_spirv_extensions",
          "GL_EXT_memory_object",
          "GL_ARB_framebuffer_no_attachments",
          "GL_NV_shader_atomic_int64"};
#endif
}
}  // namespace

OpenGLDriver::OpenGLDriver(bool allow_egl_release_thread) {
  platform_ = std::make_unique<EglPlatform>(allow_egl_release_thread);
  CHECK(platform_);
  initializePlatform();
}

OpenGLDriver::~OpenGLDriver() {}

void OpenGLDriver::initializePlatform() {
  platform_->enumerateDevices(*this, [this]() {
    const char* opengl_version = (const char*)CHECK_GL_ERROR(glGetString(GL_VERSION));
    CHECK(opengl_version) << "Unable to retrieve OpenGL version information";
    int32_t major, minor;
    sscanf(opengl_version, "%d.%d", &major, &minor);
    RUNTIME_EX_ASSERT(major >= 4 && minor >= 6,
                      "OpenGL version 4.6 required. Current OpenGL version: " +
                          std::to_string(major) + "." + std::to_string(minor));

    LOG(INFO) << "OpenGL Version: " << major << "." << minor;

    initExtensionsAndCapabilities();
    if (!queryCapability(DriverCapability::kDeviceUUID)) {
      LOG(WARNING)
          << "OpenGL Driver does not support external memory extensions, using "
             "fallback option. Please contact support@omnisci.com for additional "
             "troubleshooting.";
    }
  });
}

bool OpenGLDriver::queryCapability(const DriverCapability cap) const {
  return driver_capabilities_.find(cap) != driver_capabilities_.end();
}

uint32_t OpenGLDriver::getNumGpus() const {
  return platform_->getNumGpus();
}
std::vector<omnisci::UUID> OpenGLDriver::getUUIDs() const {
  return platform_->getUUIDs();
}

bool OpenGLDriver::supportsGLExtension(const std::string& extension) const {
  return supported_gl_extensions_.find(extension) != supported_gl_extensions_.end();
}

bool OpenGLDriver::supportsSpirvExtension(const std::string& extension) const {
  return supported_spirv_extensions_.find(extension) != supported_spirv_extensions_.end();
}

DeviceContextUqPtr OpenGLDriver::createDeviceContextInternal(const omnisci::UUID& uuid,
                                                             const DeviceId gpu_id) {
  auto device_ctx = platform_->createDeviceContext(*this, uuid, gpu_id);
  OpenGLContext::getGLFromDevice(*device_ctx)->init();
  return device_ctx;
}

void OpenGLDriver::initExtensionsAndCapabilities() {
  // An openGL context must be active before calling this function.
  // We perform this checking while enumerating devices with the default 'init'
  // eglcontext.
  // This assumes a homogeneous set of devices!
  supported_gl_extensions_.clear();
  GLint num_extensions = 0;
  CHECK_GL_ERROR(glGetIntegerv(GL_NUM_EXTENSIONS, &num_extensions));
  for (GLint i = 0; i < num_extensions; ++i) {
    supported_gl_extensions_.emplace(
        (const char*)CHECK_GL_ERROR(glGetStringi(GL_EXTENSIONS, i)));
  }

  for (const auto& extension : getRequiredExtensions()) {
    RUNTIME_EX_ASSERT(
        supportsGLExtension(extension),
        "Cannot initialize OpenGL. Extension \"" + extension + "\" is required.");
  }

  for (const auto ext_cap : g_extension_capabilities) {
    bool is_supported = true;
    for (const auto extension : ext_cap.extensions) {
      if (!supportsGLExtension(extension)) {
        is_supported = false;
        break;
      }
    }
    if (is_supported) {
      driver_capabilities_.insert(ext_cap.capability);
    }
  }

  // Gather spir-v extension list if available
  if (queryCapability(DriverCapability::kSpirV)) {
    supported_spirv_extensions_.clear();
    GLint num_spirv_extensions;
    CHECK_GL_ERROR(glGetIntegerv(GL_NUM_SPIR_V_EXTENSIONS, &num_spirv_extensions));
    for (GLint i = 0; i < num_spirv_extensions; ++i) {
      supported_spirv_extensions_.emplace(
          (const char*)CHECK_GL_ERROR(glGetStringi(GL_SPIR_V_EXTENSIONS, i)));
    }
  } else {
    LOG(WARNING)
        << "The current OpenGL driver does not support the required OpenGL-Spirv "
           "extension, using fallback option. Please contact support@omnisci.com for "
           "further troubleshooting.";
  }
}

}  // namespace GL
}  // namespace gfx
