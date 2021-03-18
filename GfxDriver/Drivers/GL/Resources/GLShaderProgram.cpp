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
#include "Shared/StringTransform.h"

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
    : Resource(device_ctx, ResourceType::kShaderProgram), program_id_{0} {
  shader_ids_.fill(0u);
}

GLShaderProgram::~GLShaderProgram() {
  cleanupResource();
}

namespace {
static std::map<ShaderStage, gl::GLenum> shader_stage_to_gl_enum = {
    {ShaderStage::kVertex, GL_VERTEX_SHADER},
    {ShaderStage::kFragment, GL_FRAGMENT_SHADER},
    {ShaderStage::kGeometry, GL_GEOMETRY_SHADER},
    {ShaderStage::kTessControl, GL_TESS_CONTROL_SHADER},
    {ShaderStage::kTessEval, GL_TESS_EVALUATION_SHADER},
    {ShaderStage::kCompute, GL_COMPUTE_SHADER}
#if ENABLE_GL_MESH_SHADER_SUPPORT
    ,
    {ShaderStage::kMeshNV, GL_MESH_SHADER_NV},
    {ShaderStage::kTaskNV, GL_TASK_SHADER_NV}
#endif  // ENABLE_GL_MESH_SHADER_SUPPORT
};
}  // namespace

GLShaderProgram::CompileResult GLShaderProgram::compileShader(
    ShaderCache& cache,
    bool use_spirv_to_glsl_compile_path) {
  GLuint id{0U};
  auto shader_stage = cache.getShaderStage();
  CHECK_LT(static_cast<int>(shader_stage), kShaderStageCount) << "Invalid ShaderStage";
  CHECK_GL_ERROR(id = glCreateShader(shader_stage_to_gl_enum[shader_stage]));
  shader_ids_[static_cast<int>(shader_stage)] = id;

  auto& spirv = cache.getSpirv();
  auto& entry_point = cache.getEntryPoint();
  CHECK(!spirv.empty());

  // pass to GL
  if (getDeviceContext().queryDriverCapability(DriverCapability::kSpirV) &&
      !use_spirv_to_glsl_compile_path) {
    // create shader directly from SPIR-V
    CHECK_GL_ERROR(glShaderBinary(1,
                                  &id,
                                  GL_SHADER_BINARY_FORMAT_SPIR_V,
                                  (void*)spirv.data(),
                                  static_cast<GLsizei>(spirv.size() * 4)));
    CHECK_GL_ERROR(glSpecializeShaderARB(id, entry_point.c_str(), 0, nullptr, nullptr));
  } else {
    // Fallback for using OpenGL without SPIR-V support or for shaders using certain
    // instructions (currently 64-bit atomic operations) which may cause the resulting
    // program to fail to link
    // Use spirv-cross to take the decorated SPIR-V back to GLSL and feed that to OpenGL
    spirv_cross::CompilerGLSL glsl(spirv);
    spirv_cross::CompilerGLSL::Options options;

    // These happen to be the default options. Set them anyway in case that changes
    options.version = 450;
    options.es = false;
    options.vulkan_semantics = false;
    glsl.set_common_options(options);

    // Add the minimal extension requirements which are otherwise stripped
    // @TODO(se/scb) split GLSL extension enables back out of the preamble code
    // and handle them explicitly in ShaderManager
    glsl.require_extension("GL_NV_gpu_shader5");
    glsl.require_extension("GL_NV_shader_atomic_int64");

    // Cross-compile back to GLSL
    std::string glsl_source(glsl.compile());
    CHECK(!glsl_source.empty());

    // Compile GLSL into a shader the old-fashioned way
    const GLchar* src = glsl_source.c_str();
    CHECK_GL_ERROR(glShaderSource(id, 1, &src, nullptr));
    CHECK_GL_ERROR(glCompileShader(id));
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
  // check compile requirements
  bool use_spirv_to_glsl_compile_path{false};
  for (auto const& cache : caches) {
    if (cache->getUseSpirvToGlslCompilePath()) {
      use_spirv_to_glsl_compile_path = true;
      break;
    }
  }

  // compile shaders
  for (auto const& cache : caches) {
    if (cache != nullptr) {
      auto compile_result = compileShader(*cache, use_spirv_to_glsl_compile_path);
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

  // create and link program
  CHECK_GL_ERROR((program_id_ = glCreateProgram()));
  RUNTIME_EX_ASSERT(program_id_ != 0,
                    "An error occurred trying to create a shader program");

  for (auto shader_id : shader_ids_) {
    if (shader_id) {
      CHECK_GL_ERROR(glAttachShader(program_id_, shader_id));
    }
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
    THROW_RUNTIME_EX("Error linking GL Program for '" +
                     std::string(resource_tracking_string) + "' (" +
                     simple_sanitize(link_result.second) + ")");
  }

  caches_ = caches;
  setUsable();
}

void GLShaderProgram::cloneTo(GLShaderProgram& dest) const {
  CHECK_GT(caches_.size(), 0u);
  DeviceContext::ContextGuard ctx_guard(&dest.getDeviceContext(), true);
  dest.initResource(getTrackingData().origin + " (clone)", caches_);
}

void GLShaderProgram::cleanupResourceBase() {
  for (auto shader_id : shader_ids_) {
    if (shader_id) {
      CHECK_GL_ERROR(glDeleteShader(shader_id));
    }
  }

  if (program_id_) {
    CHECK_GL_ERROR(glDeleteProgram(program_id_));
  }

  // everything else
  makeEmpty();
}

void GLShaderProgram::makeEmpty() {
  caches_.clear();
  shader_ids_.fill(0u);
  program_id_ = 0;
}

}  // namespace GL
}  // namespace gfx
