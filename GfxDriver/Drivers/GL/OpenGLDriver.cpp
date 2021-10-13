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
  DeviceCapabilityBits capability;
  std::vector<std::string> extensions;
};

// TODO: Decide if we are going to exclusively use UUID pairing with Cuda (dropping
// support for Cuda Id). If so then we can drop the kDeviceUUID capability and move the
// EXT_memory_object extension to the required extensions vector

// clang-format off
static const std::vector<ExtensionCapability> g_extension_capabilities{
    // OpenGL does not provide ability to query further details of external memory support
    // so just lump it all together (we only use external memory for Vulkan, but need the
    // EXT_memory_object extension for UUID support, so may as well tag the other capabilities)
    {DeviceCapabilityBits::kBufferMemoryExport, {"GL_EXT_memory_object", "GL_EXT_memory_object_fd"}},
    {DeviceCapabilityBits::kImageMemoryExport, {"GL_EXT_memory_object", "GL_EXT_memory_object_fd"}}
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

OpenGLDriver::OpenGLDriver() {
  platform_ = std::make_unique<EglPlatform>();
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
  });
}

bool OpenGLDriver::queryCapabilities(const DeviceCapabilityBits capabilities) const {
  return ((capabilities_ & capabilities) == capabilities);
}

const DeviceLimits& OpenGLDriver::getLimits() const {
  return platform_->limits_;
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

  capabilities_ = DeviceCapabilityBits::kNone;
  for (const auto ext_cap : g_extension_capabilities) {
    bool is_supported = true;
    for (const auto extension : ext_cap.extensions) {
      if (!supportsGLExtension(extension)) {
        is_supported = false;
        break;
      }
    }
    if (is_supported) {
      capabilities_ |= ext_cap.capability;
    }
  }
}

}  // namespace GL
}  // namespace gfx
