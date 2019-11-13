#include "GfxDriver/Drivers/GL/Resources/GLShader.h"

#include <glbinding/gl/functions.h>

#include <spirv_cross/spirv_glsl.hpp>
#include <spirv_cross/spirv_parser.hpp>

#include <boost/algorithm/string/predicate.hpp>

#include "GfxDriver/Drivers/GL/GLResourceManager.h"
#include "GfxDriver/Drivers/GL/MapDGL.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/Utils.h"
#include "GfxDriver/ShaderCompiler/SpirvArtifacts.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

GLShader::CompileResult GLShader::linkProgram(const GLuint program_id) {
  GLint linked;
  std::string error_string;

  MAPD_CHECK_GL_ERROR(glLinkProgram(program_id));
  MAPD_CHECK_GL_ERROR(glGetProgramiv(program_id, GL_LINK_STATUS, &linked));
  if (!linked) {
    GLint log_length;
    MAPD_CHECK_GL_ERROR(glGetProgramiv(program_id, GL_INFO_LOG_LENGTH, &log_length));
    if (log_length > 0) {
      error_string.resize(log_length);
      MAPD_CHECK_GL_ERROR(
          glGetProgramInfoLog(program_id, log_length, nullptr, &error_string[0]));
    }
  }

  return {linked, error_string};
}

GLShader::GLShader(const DeviceContext& device_ctx)
    : Shader(device_ctx), vert_shader_id_(0), geom_shader_id_(0), frag_shader_id_(0) {}

GLShader::~GLShader() {
  cleanupResource();
}

GLShader::CompileResult GLShader::compileShader(ShaderManager::Builder& builder) {
  GLuint id;
  switch (builder.getShaderStage()) {
    case ShaderStage::kVertex:
      MAPD_CHECK_GL_ERROR(vert_shader_id_ = glCreateShader(GL_VERTEX_SHADER));
      id = vert_shader_id_;
      break;
    case ShaderStage::kFragment:
      MAPD_CHECK_GL_ERROR(frag_shader_id_ = glCreateShader(GL_FRAGMENT_SHADER));
      id = frag_shader_id_;
      break;
    case ShaderStage::kGeometry:
      MAPD_CHECK_GL_ERROR(geom_shader_id_ = glCreateShader(GL_GEOMETRY_SHADER));
      id = geom_shader_id_;
      break;
    case ShaderStage::kTessControl:
    case ShaderStage::kTessEval:
    case ShaderStage::kCompute:
      CHECK(false);
  }

  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();

  // compile and cache spirv binary (undecorated)
  auto spirv = shader_mgr.buildSpirv(builder);
  auto entry_point = builder.getEntryPoint();
  CHECK(!spirv.empty());

  // decorate for this Shader
  shader_redecorator_.redecorate(spirv, shader_mgr.getReflection(builder));

  // pass to GL
  if (getDeviceContext().queryDriverCapability(DriverCapability::kSpirV)) {
    MAPD_CHECK_GL_ERROR(glShaderBinary(1,
                                       &id,
                                       GL_SHADER_BINARY_FORMAT_SPIR_V,
                                       (void*)spirv.data(),
                                       static_cast<GLsizei>(spirv.size() * 4)));
    MAPD_CHECK_GL_ERROR(glSpecializeShaderARB(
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

    MAPD_CHECK_GL_ERROR(glShaderSource(id, 1, &src, nullptr));
    MAPD_CHECK_GL_ERROR(glCompileShader(id));
    glShaderSource(id, 1, &src, nullptr);
    glCompileShader(id);
  }

  GLint compiled = 0;
  std::string error_string;

  MAPD_CHECK_GL_ERROR(glGetShaderiv(id, GL_COMPILE_STATUS, &compiled));
  if (!compiled) {
    GLint log_length;
    MAPD_CHECK_GL_ERROR(glGetShaderiv(id, GL_INFO_LOG_LENGTH, &log_length));
    if (log_length > 0) {
      error_string.resize(log_length);
      MAPD_CHECK_GL_ERROR(glGetShaderInfoLog(id, log_length, nullptr, &error_string[0]));
    }
  }

  return {compiled, error_string};
}

void GLShader::initResource(const std::string& resource_tracking_string,
                            const ShaderManager::BuilderShPtrVector& builders) {
  shader_redecorator_.initialize(false /* OpenGL */, resource_tracking_string);

  builders_ = builders;

  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto builder : builders) {
    if (builder != nullptr) {
      auto compile_result = compileShader(*builder);
      if (!compile_result.first) {
        cleanupResourceBase();
        if (shader_artifacts_enabled_in_build()) {
          shader_mgr.saveArtifacts(*builder);
        }

        // TODO(scb): add shader stage name back in
        THROW_RUNTIME_EX("Error compiling shader: " + compile_result.second + "\n");
      }
    }
  }

  // Program
  {
    MAPD_CHECK_GL_ERROR((program_id_ = glCreateProgram()));
    RUNTIME_EX_ASSERT(program_id_ != 0,
                      "An error occurred trying to create a shader program");

    MAPD_CHECK_GL_ERROR(glAttachShader(program_id_, vert_shader_id_));
    MAPD_CHECK_GL_ERROR(glAttachShader(program_id_, frag_shader_id_));
    if (geom_shader_id_) {
      MAPD_CHECK_GL_ERROR(glAttachShader(program_id_, geom_shader_id_));
    }

    auto link_result = linkProgram(program_id_);
    if (!link_result.first) {
// clean out the shader references
#ifndef NDEBUG
      for (auto builder : builders) {
        if (builder != nullptr) {
          shader_mgr.saveArtifacts(*builder);
        }
      }
#endif
      cleanupResourceBase();
      THROW_RUNTIME_EX("Error linking shader program: " + link_result.second);
    }
  }

  // extract pointers to finalized reflection objects
  // where the ShaderManager gets these from is unimportant
  // and will change as Steve rejiggers the cache
  reflections_.clear();
  for (auto const& builder : builders_) {
    reflections_.push_back(&shader_mgr.getReflection(*builder));
  }

  // capture local uniform buffer info
  std::unordered_set<std::string_view> found_names;
  std::unordered_set<int> found_bindings;
  // for each shader
  for (auto const& reflection : reflections_) {
    // get the UBO names in this shader
    auto const uniform_buffer_names = reflection->getAllUniformBufferNames();
    for (auto const& uniform_buffer_name : uniform_buffer_names) {
      // get binding and size for this UBO by name and validate
      auto binding =
          reflection->getUniformBufferBinding(std::string(uniform_buffer_name));
      auto block_size =
          reflection->getUniformBufferBlockSize(std::string(uniform_buffer_name));
      CHECK(binding >= 0 && block_size > 0)
          << "Failed to get binding and/or size for UBO '" << uniform_buffer_name
          << "' in Shader '" << getTrackingData().origin << "'";

      // disallow duplicate names or bindings across all shaders
      CHECK(found_names.find(uniform_buffer_name) == found_names.end())
          << "Found duplicate UBO name '" << uniform_buffer_name << "' in Shader '"
          << getTrackingData().origin << "'";
      CHECK(found_bindings.find(binding) == found_bindings.end())
          << "Found duplicate UBO binding " << binding << " for UBO '"
          << uniform_buffer_name << "' in Shader '" << getTrackingData().origin << "'";
      found_names.insert(uniform_buffer_name);
      found_bindings.insert(binding);

      // round up the required size to the UBO alignment for the device
      // otherwise the UBO creation will throw a warning
      uint64_t ubo_alignment =
          getDeviceContext().getDeviceLimits().uniform_buffer_alignment;
      uint64_t required_buffer_size =
          (((uint64_t)block_size + ubo_alignment - 1) / ubo_alignment) * ubo_alignment;

      // store the binding and rounded-up size for later introspection by Material
      local_uniform_buffer_creation_info_.emplace_back((uint32_t)binding,
                                                       required_buffer_size);
    }
  }

  setUsable();
}

void GLShader::cloneTo(GLShader& dest) const {
  CHECK_GT(builders_.size(), 0u);
  DeviceContext::ContextGuard ctx_guard(&dest.getDeviceContext(), true);
  dest.initResource(getTrackingData().origin + " (clone)", builders_);
}

void GLShader::cleanupResourceBase() {
  // delete shaders
  if (vert_shader_id_) {
    MAPD_CHECK_GL_ERROR(glDeleteShader(vert_shader_id_));
  }
  if (geom_shader_id_) {
    MAPD_CHECK_GL_ERROR(glDeleteShader(geom_shader_id_));
  }
  if (frag_shader_id_) {
    MAPD_CHECK_GL_ERROR(glDeleteShader(frag_shader_id_));
  }
  if (program_id_) {
    MAPD_CHECK_GL_ERROR(glDeleteProgram(program_id_));
  }

  // everything else
  makeEmpty();
}

void GLShader::makeEmpty() {
  builders_.clear();
  reflections_.clear();
  vert_shader_id_ = 0;
  geom_shader_id_ = 0;
  frag_shader_id_ = 0;
  program_id_ = 0;
  shader_redecorator_.clear();
}

bool GLShader::hasUniformAttribute(const std::string& attr_name) const {
  for (auto const& reflection : reflections_) {
    if (reflection->hasUniformBufferAttr(attr_name)) {
      return true;
    }
  }
  return false;
}

void GLShader::setSamplerAttribute(const std::string& attr_name,
                                   const Texture2d* texture) {
  GLuint texture_unit, array_size;
  std::tie(texture_unit, array_size) = getSamplerTextureUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, 1U);
  const GLuint id = texture->getResourceHandle();
  MAPD_CHECK_GL_ERROR(glBindTextures(texture_unit, 1, &id));
}

void GLShader::setSamplerAttribute(const std::string& attr_name,
                                   const Texture2dArray* texture_array) {
  GLuint texture_unit, array_size;
  std::tie(texture_unit, array_size) = getSamplerTextureUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, 1U);
  const GLuint id = texture_array->getResourceHandle();
  MAPD_CHECK_GL_ERROR(glBindTextures(texture_unit, 1, &id));
}

void GLShader::setSamplerArrayAttribute(const std::string& attr_name,
                                        const std::vector<Texture2d*>& textures) {
  GLuint first_texture_unit, array_size;
  std::tie(first_texture_unit, array_size) = getSamplerTextureUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, textures.size());
  std::vector<GLuint> ids;
  ids.reserve(array_size);
  for (auto const& texture : textures) {
    ids.push_back(texture->getResourceHandle());
  }
  MAPD_CHECK_GL_ERROR(glBindTextures(first_texture_unit, array_size, &ids[0]));
}

void GLShader::setSamplerArrayAttribute(
    const std::string& attr_name,
    const std::vector<Texture2dArray*>& texture_arrays) {
  GLuint first_texture_unit, array_size;
  std::tie(first_texture_unit, array_size) = getSamplerTextureUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, texture_arrays.size());
  std::vector<GLuint> ids;
  ids.reserve(array_size);
  for (auto const& texture_array : texture_arrays) {
    ids.push_back(texture_array->getResourceHandle());
  }
  MAPD_CHECK_GL_ERROR(glBindTextures(first_texture_unit, array_size, &ids[0]));
}

void GLShader::setImageLoadStoreAttribute(const std::string& attr_name,
                                          const Texture2d* texture) {
  GLuint image_unit, array_size;
  std::tie(image_unit, array_size) = getStorageImageImageUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, 1U);
  const GLuint id = texture->getResourceHandle();
  MAPD_CHECK_GL_ERROR(glBindImageTextures(image_unit, 1, &id));
}

void GLShader::setImageLoadStoreAttribute(const std::string& attr_name,
                                          const Texture2dArray* texture_array) {
  GLuint first_image_unit, array_size;
  std::tie(first_image_unit, array_size) =
      getStorageImageImageUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, 1U);
  const GLuint id = texture_array->getResourceHandle();
  MAPD_CHECK_GL_ERROR(glBindImageTextures(first_image_unit, 1, &id));
}

void GLShader::setImageLoadStoreAttribute(const std::string& attr_name,
                                          const std::vector<Texture2d*>& textures) {
  GLuint first_image_unit, array_size;
  std::tie(first_image_unit, array_size) =
      getStorageImageImageUnitAndArraySize(attr_name);
  CHECK_EQ(array_size, textures.size());
  std::vector<GLuint> ids;
  ids.reserve(array_size);
  for (auto const& texture : textures) {
    ids.push_back(texture->getResourceHandle());
  }
  MAPD_CHECK_GL_ERROR(glBindImageTextures(first_image_unit, array_size, &ids[0]));
}

void GLShader::bindShaderStorageBufferToBlock(const std::string& block_name,
                                              const Buffer* ssbo) {
  for (auto const& reflection : reflections_) {
    auto buffer_binding = reflection->getShaderStorageBufferBinding(block_name);
    if (buffer_binding >= 0) {
      auto gl_context = OpenGLContext::getGLFromDevice(getDeviceContext());
      gl_context->bindShaderStorageBuffer(buffer_binding, ssbo);
      return;
    }
  }
  RUNTIME_EX_ASSERT(false,
                    "Shader Storage Block '" + block_name +
                        "' does not exist in shader. Cannot get binding.");
}

bool GLShader::hasVertexAttribute(const std::string& attr_name) const {
  for (auto const& reflection : reflections_) {
    if (reflection->hasVertexAttr(attr_name)) {
      return true;
    }
  }
  return false;
}

uint32_t GLShader::getVertexAttributeLocation(const std::string& attr_name) const {
  for (auto const& reflection : reflections_) {
    if (reflection->hasVertexAttr(attr_name)) {
      return (uint32_t)reflection->getVertexAttrLocation(attr_name);
    }
  }
  RUNTIME_EX_ASSERT(false,
                    "Attribute '" + attr_name +
                        "' does not exist in shader. Cannot get attribute location.");
}

const ShaderReflection::ItemInfo& GLShader::getUniformBlockAttrInfo(
    const std::string& attr_name) const {
  for (auto const& reflection : reflections_) {
    auto const& ai = reflection->getUniformBufferAttrItemInfo(attr_name);
    if (ai.binding_or_location >= 0) {
      return ai;
    }
  }
  THROW_RUNTIME_EX("Failed to find Uniform Block AttrInfo for '" + attr_name + "'");
  static ShaderReflection::ItemInfo avoid_warning;
  return avoid_warning;
}

std::pair<gl::GLuint, gl::GLuint> GLShader::getStorageImageImageUnitAndArraySize(
    const std::string& storage_image_name) {
  int image_unit{-1};
  int array_size{-1};
  for (auto const& reflection : reflections_) {
    auto binding = reflection->getStorageImageBinding(storage_image_name);
    if (binding >= 0) {
      image_unit = binding;
      array_size = reflection->getStorageImageArraySize(storage_image_name);
      break;
    }
  }
  CHECK_GE(image_unit, 0) << "Failed to find Storage Image '" << storage_image_name
                          << "'";
  return std::make_pair(static_cast<GLuint>(image_unit), static_cast<GLuint>(array_size));
}

std::pair<gl::GLuint, gl::GLuint> GLShader::getSamplerTextureUnitAndArraySize(
    const std::string& sampler_name) {
  int texture_unit{-1};
  int array_size{-1};
  for (auto const& reflection : reflections_) {
    auto binding = reflection->getSamplerBinding(sampler_name);
    if (binding >= 0) {
      texture_unit = binding;
      array_size = reflection->getSamplerArraySize(sampler_name);
      break;
    }
  }
  CHECK_GE(texture_unit, 0) << "Failed to find Sampler '" << sampler_name << "'";
  return std::make_pair(static_cast<GLuint>(texture_unit),
                        static_cast<GLuint>(array_size));
}

}  // namespace GL
}  // namespace GfxDriver
