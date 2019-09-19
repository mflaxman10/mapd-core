#include "GfxDriver/Drivers/GL/OpenGLDriver.h"

#include <array>
#include <string>

#include <glbinding/Binding.h>
#include <glbinding/gl/extension.h>
#include <glbinding/gl/gl.h>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Drivers/GL/MapDGL.h"
#include "GfxDriver/Drivers/GL/Resources/GLBufferLayout.h"
#include "GfxDriver/Drivers/GL/TypeGL.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Drivers/GL/egl/EglPlatform.h"
#include "Shared/scope.h"

using namespace gl;

namespace GfxDriver {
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
    {DriverCapability::kExternalMemoryObject, {"GL_EXT_memory_object", "GL_EXT_memory_object_fd"}},
    {DriverCapability::kExternalSemaphore, {"GL_EXT_semaphore", "GL_EXT_semaphore_fd"}}};
// clang-format on

namespace {
std::vector<std::string> getRequiredExtensions() {
  return {"GL_NV_vertex_attrib_integer_64bit"};
}
}  // namespace

OpenGLDriver::OpenGLDriver() {
  platform_ = std::make_unique<EglPlatform>();
  CHECK(platform_);
  initializePlatform();
  GLBaseBufferLayout::initializeAttributeTypes();
}

OpenGLDriver::~OpenGLDriver() {}

void OpenGLDriver::initializePlatform() {
  platform_->enumerateDevices([this]() -> bool {
    const char* opengl_version =
        (const char*)MAPD_CHECK_GL_ERROR(glGetString(GL_VERSION));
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
      return false;
    } else {
      return true;
    }
  });
}

bool OpenGLDriver::queryCapability(const DriverCapability cap) const {
  return driver_capabilities_.find(cap) != driver_capabilities_.end();
}

uint32_t OpenGLDriver::getNumGpus() const {
  return platform_->getNumGpus();
}

bool OpenGLDriver::supportsGLExtension(const std::string& extension) const {
  return supported_gl_extensions_.find(extension) != supported_gl_extensions_.end();
}

bool OpenGLDriver::supportsSpirvExtension(const std::string& extension) const {
  return supported_spirv_extensions_.find(extension) != supported_spirv_extensions_.end();
}

DeviceContextUqPtr OpenGLDriver::createDeviceContextInternal(
    const omnisci::UUID& uuid,
    const DeviceId gpu_id,
    const BaseDriver& driver,
    const ShaderManager& shader_mgr) {
  return platform_->createDeviceContext(driver, uuid, gpu_id);
}

void OpenGLDriver::initExtensionsAndCapabilities() {
  // An openGL context must be active before calling this function.
  // We perform this checking while enumerating devices with the default 'init'
  // eglcontext.
  supported_gl_extensions_.clear();
  GLint num_extensions = 0;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_NUM_EXTENSIONS, &num_extensions));
  for (GLint i = 0; i < num_extensions; ++i) {
    supported_gl_extensions_.emplace(
        (const char*)MAPD_CHECK_GL_ERROR(glGetStringi(GL_EXTENSIONS, i)));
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
    MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_NUM_SPIR_V_EXTENSIONS, &num_spirv_extensions));
    for (GLint i = 0; i < num_spirv_extensions; ++i) {
      supported_spirv_extensions_.emplace(
          (const char*)MAPD_CHECK_GL_ERROR(glGetStringi(GL_SPIR_V_EXTENSIONS, i)));
    }
  } else {
    LOG(WARNING)
        << "The current OpenGL driver does not support the required OpenGL-Spirv "
           "extension, using fallback option. Please contact support@omnisci.com for "
           "further troubleshooting.";
  }

  // Build the extension string to prepend to the GLSL shaders
  if (supportsGLExtension("GL_NV_gpu_shader5")) {
    shader_extension_str_ =
        "#extension GL_NV_gpu_shader5 : enable\n#define EXT_GL_NV_gpu_shader5 1\n";
  } else if (supportsGLExtension("GL_ARB_gpu_shader5") &&
             supportsGLExtension("GL_ARB_gpu_shader_int64")) {
    shader_extension_str_ =
        "#extension GL_ARB_gpu_shader5 : enable\n#extension GL_ARB_gpu_shader_int64 : "
        "enable\n#define EXT_GL_ARB_gpu_shader5 1\n";
  } else if (supportsGLExtension("GL_AMD_gpu_shader_int64")) {
    shader_extension_str_ =
        "#extension GL_AMD_gpu_shader_int64 : enable\n#define "
        "EXT_GL_AMD_gpu_shader_int64 1\n";
  }
}

std::string OpenGLDriver::getShaderTypeDefinesMacro() const {
  // creates all the macros for the GL types to be used
  // in shaders that need pre-processing of types in #if/#elif
  // This must be called with a gl context active
  // NOTE: can't use GL_ as the prefix as those are considered
  // reserved words

  std::string rtn =
      ""
      "#define BOOL " +
      std::to_string(static_cast<unsigned int>(GL_BOOL)) +
      "\n"
      "#define BOOL_VEC2 " +
      std::to_string(static_cast<unsigned int>(GL_BOOL_VEC2)) +
      "\n"
      "#define BOOL_VEC3 " +
      std::to_string(static_cast<unsigned int>(GL_BOOL_VEC3)) +
      "\n"
      "#define BOOL_VEC4 " +
      std::to_string(static_cast<unsigned int>(GL_BOOL_VEC4)) +
      "\n"
      "#define INT " +
      std::to_string(static_cast<unsigned int>(GL_INT)) +
      "\n"
      "#define INT_VEC2 " +
      std::to_string(static_cast<unsigned int>(GL_INT_VEC2)) +
      "\n"
      "#define INT_VEC3 " +
      std::to_string(static_cast<unsigned int>(GL_INT_VEC3)) +
      "\n"
      "#define INT_VEC4 " +
      std::to_string(static_cast<unsigned int>(GL_INT_VEC4)) +
      "\n"
      "#define FLOAT " +
      std::to_string(static_cast<unsigned int>(GL_FLOAT)) +
      "\n"
      "#define FLOAT_VEC2 " +
      std::to_string(static_cast<unsigned int>(GL_FLOAT_VEC2)) +
      "\n"
      "#define FLOAT_VEC3 " +
      std::to_string(static_cast<unsigned int>(GL_FLOAT_VEC3)) +
      "\n"
      "#define FLOAT_VEC4 " +
      std::to_string(static_cast<unsigned int>(GL_FLOAT_VEC4)) +
      "\n"
      "#define DOUBLE " +
      std::to_string(static_cast<unsigned int>(GL_DOUBLE)) +
      "\n"
      "#define DOUBLE_VEC2 " +
      std::to_string(static_cast<unsigned int>(GL_DOUBLE_VEC2)) +
      "\n"
      "#define DOUBLE_VEC3 " +
      std::to_string(static_cast<unsigned int>(GL_DOUBLE_VEC3)) +
      "\n"
      "#define DOUBLE_VEC4 " +
      std::to_string(static_cast<unsigned int>(GL_DOUBLE_VEC4)) +
      "\n"
      "#define UNSIGNED_INT " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT)) +
      "\n"
      "#define UNSIGNED_INT_VEC2 " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT_VEC2)) +
      "\n"
      "#define UNSIGNED_INT_VEC3 " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT_VEC3)) +
      "\n"
      "#define UNSIGNED_INT_VEC4 " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT_VEC4)) +
      "\n"
      "#define UNSIGNED_INT64_NV " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT64_NV)) +
      "\n"
      "#define UNSIGNED_INT64_VEC2_NV " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT64_VEC2_NV)) +
      "\n"
      "#define UNSIGNED_INT64_VEC3_NV " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT64_VEC3_NV)) +
      "\n"
      "#define UNSIGNED_INT64_VEC4_NV " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT64_VEC4_NV)) +
      "\n"
      "#define INT64_NV " +
      std::to_string(static_cast<unsigned int>(GL_INT64_NV)) +
      "\n"
      "#define INT64_VEC2_NV " +
      std::to_string(static_cast<unsigned int>(GL_INT64_VEC2_NV)) +
      "\n"
      "#define INT64_VEC3_NV " +
      std::to_string(static_cast<unsigned int>(GL_INT64_VEC3_NV)) +
      "\n"
      "#define INT64_VEC4_NV " +
      std::to_string(static_cast<unsigned int>(GL_INT64_VEC4_NV)) + "\n";
  return rtn + "\n";
}

std::string OpenGLDriver::getShaderExtensionStr() const {
  return shader_extension_str_;
}

}  // namespace GL
}  // namespace GfxDriver
