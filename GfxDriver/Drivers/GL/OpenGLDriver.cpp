#include <array>
#include <string>

#include <glbinding/Binding.h>
#include <glbinding/gl/extension.h>
#include <glbinding/gl/gl.h>

#include "Shared/scope.h"

#include "GfxDriver/DeviceContext.h"

#include "MapDGL.h"
#include "OpenGLDriver.h"
#include "Resources/GLBufferLayout.h"
#include "TypeGL.h"
#include "Types.h"
#include "egl/EglPlatform.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

struct extensionCapability {
  DriverCapability capability;
  std::vector<std::string> extList;
};

// TODO: Decide if we are going to exclusively use UUID pairing with Cuda (dropping
// support for Cuda Id). If so then we can drop the kDeviceUUID capability and move the
// EXT_memory_object extension to the required extensions vector

// clang-format off
const std::vector<extensionCapability> extensionCapabilities{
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

OpenGLDriver::OpenGLDriver(uint32_t startGpu) {
  _platformPtr = std::make_unique<EglPlatform>();
  CHECK(_platformPtr);
  _initializePlatform(startGpu);
  GLBaseBufferLayout::initializeAttributeTypes();
}

OpenGLDriver::~OpenGLDriver() {}

void OpenGLDriver::_initializePlatform(uint32_t startGpu) {
  _platformPtr->enumerateDevices([this] {
    const char* opengl_version =
        (const char*)MAPD_CHECK_GL_ERROR(glGetString(GL_VERSION));
    if (opengl_version) {
      int32_t major, minor;
      sscanf(opengl_version, "%d.%d", &major, &minor);
      RUNTIME_EX_ASSERT(major >= 4 && minor >= 6,
                        "OpenGL version 4.6 required. Current OpenGL version: " +
                            std::to_string(major) + "." + std::to_string(minor));

      LOG(INFO) << "OpenGL Version: " << major << "." << minor;

      _initExtensionsAndCapabilities();
    }
  });
}

bool OpenGLDriver::queryCapability(const DriverCapability cap) const {
  return _driverCapabilities.find(cap) != _driverCapabilities.end();
}

uint32_t OpenGLDriver::getNumGpus() const {
  return _platformPtr->getNumGpus();
}

bool OpenGLDriver::_supportsGLExtension(const std::string& extStr) const {
  return _supportedGLExtensions.find(extStr) != _supportedGLExtensions.end();
}

bool OpenGLDriver::_supportsSpirvExtension(const std::string& extStr) const {
  return _supportedSpirvExtensions.find(extStr) != _supportedSpirvExtensions.end();
}

DeviceContextUqPtr OpenGLDriver::_createDeviceContext(
    const BaseDriver& driver,
    const Settings::WindowSettings& windowSettings,
    const Settings::RendererSettings& rendererSettings) {
  return _platformPtr->createDeviceContext(driver, windowSettings, rendererSettings);
}

void OpenGLDriver::_initExtensionsAndCapabilities() {
  // An openGL context must be active before calling this function.
  // We perform this checking while enumerating devices with the default 'init'
  // eglcontext.
  _supportedGLExtensions.clear();
  GLint num_extensions = 0;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_NUM_EXTENSIONS, &num_extensions));
  for (GLint i = 0; i < num_extensions; ++i) {
    _supportedGLExtensions.emplace(
        (const char*)MAPD_CHECK_GL_ERROR(glGetStringi(GL_EXTENSIONS, i)));
  }

  for (const auto& extension : getRequiredExtensions()) {
    RUNTIME_EX_ASSERT(
        _supportsGLExtension(extension),
        "Cannot initialize OpenGL. Extension \"" + extension + "\" is required.");
  }

  for (const auto ext_cap : extensionCapabilities) {
    bool is_supported = true;
    for (const auto extension : ext_cap.extList) {
      if (!_supportsGLExtension(extension)) {
        is_supported = false;
        break;
      }
    }
    if (is_supported) {
      _driverCapabilities.insert(ext_cap.capability);
    }
  }

  // Gather spir-v extension list if available
  if (queryCapability(DriverCapability::kSpirV)) {
    _supportedSpirvExtensions.clear();
    GLint num_spirv_extensions;
    MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_NUM_SPIR_V_EXTENSIONS, &num_spirv_extensions));
    for (GLint i = 0; i < num_spirv_extensions; ++i) {
      _supportedSpirvExtensions.emplace(
          (const char*)MAPD_CHECK_GL_ERROR(glGetStringi(GL_SPIR_V_EXTENSIONS, i)));
    }
  } else {
    LOG(WARNING)
        << "The current OpenGL driver does not support the required OpenGL-Spirv "
           "extension, using fallback option. Please contact OmniSci support for "
           "further troubleshooting.";
  }

  // Build the extension string to prepend to the GLSL shaders
  if (_supportsGLExtension("GL_NV_gpu_shader5")) {
    _shaderExtensionStr =
        "#extension GL_NV_gpu_shader5 : enable\n#define EXT_GL_NV_gpu_shader5 1\n";
  } else if (_supportsGLExtension("GL_ARB_gpu_shader5") &&
             _supportsGLExtension("GL_ARB_gpu_shader_int64")) {
    _shaderExtensionStr =
        "#extension GL_ARB_gpu_shader5 : enable\n#extension GL_ARB_gpu_shader_int64 : "
        "enable\n#define EXT_GL_ARB_gpu_shader5 1\n";
  } else if (_supportsGLExtension("GL_AMD_gpu_shader_int64")) {
    _shaderExtensionStr =
        "#extension GL_AMD_gpu_shader_int64 : enable\n#define "
        "EXT_GL_AMD_gpu_shader_int64 1\n";
  }
}

std::string OpenGLDriver::_getShaderTypeDefinesMacro() const {
  // creates all the macros for the GL types to be used
  // in shaders that need pre-processing of types in #if/#elif
  // This must be called with a gl context active
  // NOTE: can't use GL_ as the prefix as those are considered
  // reserved words, so using _GL_ as the prefix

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

std::string OpenGLDriver::_getShaderExtensionStr() const {
  return _shaderExtensionStr;
}

}  // namespace GL
}  // namespace GfxDriver
