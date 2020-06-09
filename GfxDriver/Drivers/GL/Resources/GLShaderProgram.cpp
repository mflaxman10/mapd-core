#include "GfxDriver/Drivers/GL/Resources/GLShaderProgram.h"

#include <glbinding/gl/functions.h>

#include <spirv_cross/spirv_glsl.hpp>
#include <spirv_cross/spirv_parser.hpp>

#include <boost/algorithm/string/predicate.hpp>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/GLResourceManager.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/Utils.h"
#include "GfxDriver/ShaderCompiler/SpirvArtifacts.h"

using namespace gl;

namespace gfx {
namespace GL {

GLShaderProgram::CompileResult GLShaderProgram::linkProgram() {
  GLint linked;
  std::string error_string;

  CHECK_GL_ERROR(glLinkProgram(program_id_));
  CHECK_GL_ERROR(glGetProgramiv(program_id_, GL_LINK_STATUS, &linked));
  if (!linked) {
    GLint log_length;
    CHECK_GL_ERROR(glGetProgramiv(program_id_, GL_INFO_LOG_LENGTH, &log_length));
    if (log_length > 0) {
      error_string.resize(log_length);
      CHECK_GL_ERROR(
          glGetProgramInfoLog(program_id_, log_length, nullptr, &error_string[0]));
    }
  }

  return {linked, error_string};
}

GLShaderProgram::GLShaderProgram(const DeviceContext& device_ctx)
    : Resource(device_ctx, ResourceType::kShaderProgram)
    , vert_shader_id_(0)
    , geom_shader_id_(0)
    , frag_shader_id_(0)
    , program_id_(0) {}

GLShaderProgram::~GLShaderProgram() {
  cleanupResource();
}

GLShaderProgram::CompileResult GLShaderProgram::compileShader(ShaderCache& cache) {
  GLuint id;
  switch (cache.getShaderStage()) {
    case ShaderStage::kVertex:
      CHECK_GL_ERROR(vert_shader_id_ = glCreateShader(GL_VERTEX_SHADER));
      id = vert_shader_id_;
      break;
    case ShaderStage::kFragment:
      CHECK_GL_ERROR(frag_shader_id_ = glCreateShader(GL_FRAGMENT_SHADER));
      id = frag_shader_id_;
      break;
    case ShaderStage::kGeometry:
      CHECK_GL_ERROR(geom_shader_id_ = glCreateShader(GL_GEOMETRY_SHADER));
      id = geom_shader_id_;
      break;
    case ShaderStage::kTessControl:
    case ShaderStage::kTessEval:
    case ShaderStage::kCompute:
      CHECK(false);
  }

  auto& spirv = cache.getSpirv();
  auto& entry_point = cache.getEntryPoint();
  CHECK(!spirv.empty());

  // pass to GL
  if (getDeviceContext().queryDriverCapability(DriverCapability::kSpirV)) {
    CHECK_GL_ERROR(glShaderBinary(1,
                                  &id,
                                  GL_SHADER_BINARY_FORMAT_SPIR_V,
                                  (void*)spirv.data(),
                                  static_cast<GLsizei>(spirv.size() * 4)));
    CHECK_GL_ERROR(glSpecializeShaderARB(
        id, entry_point.empty() ? "main" : entry_point.c_str(), 0, nullptr, nullptr));
  } else {
    // Fallback for using OpenGL without spir-v support. Use spirv-cross to take
    // the layout decorated spirv back to GLSL and feed that to OpenGL.
    spirv_cross::CompilerGLSL glsl(spirv);
    spirv_cross::CompilerGLSL::Options options;
    // These happen to be the default options. Set them anyway in case that changes
    options.version = 450;
    options.es = false;
    options.vulkan_semantics = false;
    glsl.set_common_options(options);
    std::string glsl_source(glsl.compile());

    CHECK(!glsl_source.empty());
    const GLchar* src = glsl_source.c_str();

    CHECK_GL_ERROR(glShaderSource(id, 1, &src, nullptr));
    CHECK_GL_ERROR(glCompileShader(id));
    glShaderSource(id, 1, &src, nullptr);
    glCompileShader(id);
  }

  GLint compiled = 0;
  std::string error_string;

  CHECK_GL_ERROR(glGetShaderiv(id, GL_COMPILE_STATUS, &compiled));
  if (!compiled) {
    GLint log_length;
    CHECK_GL_ERROR(glGetShaderiv(id, GL_INFO_LOG_LENGTH, &log_length));
    if (log_length > 0) {
      error_string.resize(log_length);
      CHECK_GL_ERROR(glGetShaderInfoLog(id, log_length, nullptr, &error_string[0]));
    }
  }

  return {compiled, error_string};
}

void GLShaderProgram::initResource(std::string_view resource_tracking_string,
                                   const ShaderCacheShPtrVector& caches) {
  caches_ = caches;

  for (auto const& cache : caches) {
    if (cache != nullptr) {
      auto compile_result = compileShader(*cache);
      if (!compile_result.first) {
        cleanupResourceBase();
        // TODO(matt.t): Disabled as we convert from builder to caches
        //        if (shader_artifacts_enabled_in_build()) {
        //          shader_mgr.saveArtifacts(*builder);
        //        }

        // TODO(scb): add shader stage name back in
        THROW_RUNTIME_EX("Error compiling shader: " + compile_result.second + "\n");
      }
    }
  }

  // Program
  {
    CHECK_GL_ERROR((program_id_ = glCreateProgram()));
    RUNTIME_EX_ASSERT(program_id_ != 0,
                      "An error occurred trying to create a shader program");

    CHECK_GL_ERROR(glAttachShader(program_id_, vert_shader_id_));
    CHECK_GL_ERROR(glAttachShader(program_id_, frag_shader_id_));
    if (geom_shader_id_) {
      CHECK_GL_ERROR(glAttachShader(program_id_, geom_shader_id_));
    }

    auto link_result = linkProgram();
    if (!link_result.first) {
// clean out the shader references
#ifndef NDEBUG
      // TODO(matt.t): fix this to work with caches
//      for (auto builder : caches) {
//        if (builder != nullptr) {
//          shader_mgr.saveArtifacts(*builder);
//        }
//      }
#endif
      cleanupResourceBase();
      THROW_RUNTIME_EX("Error linking shader program: " + link_result.second);
    }
  }

  setUsable();
}

void GLShaderProgram::cloneTo(GLShaderProgram& dest) const {
  CHECK_GT(caches_.size(), 0u);
  DeviceContext::ContextGuard ctx_guard(&dest.getDeviceContext(), true);
  dest.initResource(getTrackingData().origin + " (clone)", caches_);
}

void GLShaderProgram::cleanupResourceBase() {
  // delete shaders
  if (vert_shader_id_) {
    CHECK_GL_ERROR(glDeleteShader(vert_shader_id_));
  }
  if (geom_shader_id_) {
    CHECK_GL_ERROR(glDeleteShader(geom_shader_id_));
  }
  if (frag_shader_id_) {
    CHECK_GL_ERROR(glDeleteShader(frag_shader_id_));
  }
  if (program_id_) {
    CHECK_GL_ERROR(glDeleteProgram(program_id_));
  }

  // everything else
  makeEmpty();
}

void GLShaderProgram::makeEmpty() {
  caches_.clear();
  vert_shader_id_ = 0;
  geom_shader_id_ = 0;
  frag_shader_id_ = 0;
  program_id_ = 0;
}

}  // namespace GL
}  // namespace gfx
