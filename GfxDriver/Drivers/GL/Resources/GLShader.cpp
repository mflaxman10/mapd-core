#include "GfxDriver/Drivers/GL/Resources/GLShader.h"

#include <spirv_cross/spirv_glsl.hpp>
#include <spirv_cross/spirv_parser.hpp>

#include <boost/algorithm/string/predicate.hpp>

#include "GfxDriver/Drivers/GL/GLResourceManager.h"
#include "GfxDriver/Drivers/GL/MapDGL.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLShaderAttrInfo.h"
#include "GfxDriver/Drivers/GL/Resources/GLShaderBlockLayout.h"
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

  setupUniformBlocksAndAttrs();

  setUsable();
}

void GLShader::cloneTo(GLShader& dest) const {
  CHECK_GT(builders_.size(), 0u);
  DeviceContext::ContextGuard ctx_guard(&dest.getDeviceContext(), true);
  dest.initResource(getTrackingData().origin + " (clone)", builders_);
}

void GLShader::setupUniformBlocksAndAttrs() {
  GLchar attr_name[512];

  // stage 1
  // fetch info on all uniform blocks
  // capture their size and binding for later introspection

  GLint num_active_uniform_blocks = -1;
  MAPD_CHECK_GL_ERROR(
      glGetProgramiv(program_id_, GL_ACTIVE_UNIFORM_BLOCKS, &num_active_uniform_blocks));

  for (GLint i = 0; i < num_active_uniform_blocks; ++i) {
    MAPD_CHECK_GL_ERROR(
        glGetActiveUniformBlockName(program_id_, i, 512, nullptr, attr_name));
    std::string attrBlockName(attr_name);

    GLint buffer_binding = -1;
    MAPD_CHECK_GL_ERROR(glGetActiveUniformBlockiv(
        program_id_, i, GL_UNIFORM_BLOCK_BINDING, &buffer_binding));
    CHECK_GE(buffer_binding, 0);

    GLint buffer_size = -1;
    MAPD_CHECK_GL_ERROR(glGetActiveUniformBlockiv(
        program_id_, i, GL_UNIFORM_BLOCK_DATA_SIZE, &buffer_size));
    CHECK_GT(buffer_size, 0);

    // round up the required size to the UBO alignment for the device
    // otherwise the UBO creation will throw a warning
    uint64_t ubo_alignment = GLShaderBlockLayout::getUniformBufferAlignmentBytes();
    uint64_t actual_buffer_size =
        ((buffer_size + ubo_alignment - 1) / ubo_alignment) * ubo_alignment;

    // store the binding and rounded-up size for later introspection by Material
    local_uniform_buffer_creation_info_.emplace_back(buffer_binding, actual_buffer_size);
  }

  // now scan all the uniforms and capture info on those that are NOT in a block
  // this will be the samplers and storage images

  uniform_attrs_.clear();

  GLint num_active_uniforms = -1;
  MAPD_CHECK_GL_ERROR(
      glGetProgramiv(program_id_, GL_ACTIVE_UNIFORMS, &num_active_uniforms));

  for (GLuint i = 0; i < static_cast<GLuint>(num_active_uniforms); ++i) {
    // only consider uniforms that are NOT in a block
    GLint block_index = -1;
    MAPD_CHECK_GL_ERROR(
        glGetActiveUniformsiv(program_id_, 1, &i, GL_UNIFORM_BLOCK_INDEX, &block_index));
    if (block_index >= 0) {
      continue;
    }

    // get name
    MAPD_CHECK_GL_ERROR(glGetActiveUniformName(program_id_, i, 512, nullptr, attr_name));

    // validate name
    std::string attr_full_name_str(attr_name);
    CHECK(attr_full_name_str.find(".") == std::string::npos);

    // ignore at least one built-in which nVidia seems to present here
    if (attr_full_name_str.substr(0, 3) == "gl_") {
      LOG_IF(WARNING, attr_full_name_str != "gl_SamplePositions[0]")
          << "Found unexpected GL built-in uniform '" << attr_full_name_str << "'";
      continue;
    }

    // remove any array suffix
    if (boost::algorithm::ends_with(attr_full_name_str, "[0]")) {
      attr_full_name_str.erase(attr_full_name_str.size() - 3, 3);
    }

    // get type and size
    GLint attr_type = -1;
    GLint attr_size = -1;
    MAPD_CHECK_GL_ERROR(
        glGetActiveUniformsiv(program_id_, 1, &i, GL_UNIFORM_TYPE, &attr_type));
    MAPD_CHECK_GL_ERROR(
        glGetActiveUniformsiv(program_id_, 1, &i, GL_UNIFORM_SIZE, &attr_size));

    // get location
    GLuint attr_location = MAPD_CHECK_GL_ERROR(
        glGetUniformLocation(program_id_, attr_full_name_str.c_str()));

    // store
    uniform_attrs_.insert(
        make_pair(attr_full_name_str,
                  createUniformAttrInfoPtr(
                      static_cast<GLenum>(attr_type), attr_size, attr_location)));
  }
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
  uniform_attrs_.clear();
  vert_shader_id_ = 0;
  geom_shader_id_ = 0;
  frag_shader_id_ = 0;
  program_id_ = 0;
  shader_redecorator_.clear();
}

UniformAttrInfo* GLShader::validateAttr(const std::string& attr_name) {
  validateUsability(__FILE__, __LINE__);

  auto itr = uniform_attrs_.find(attr_name);

  // TODO(croot): check if bound
  RUNTIME_EX_ASSERT(
      itr != uniform_attrs_.end(),
      "Uniform attribute \"" + attr_name + "\" is not defined in the shader.");

  return itr->second.get();
}

UniformSamplerAttr* GLShader::validateSamplerAttr(const std::string& attr_name) {
  auto info = validateAttr(attr_name);
  auto sampler_attr = dynamic_cast<UniformSamplerAttr*>(info);

  RUNTIME_EX_ASSERT(sampler_attr != nullptr,
                    "Uniform attribute: " + attr_name + " is not a sampler attribute.");

  return sampler_attr;
}

UniformImageLoadStoreAttr* GLShader::validateImageLoadStoreAttr(
    const std::string& attr_name) {
  auto info = validateAttr(attr_name);
  auto img_attr = dynamic_cast<UniformImageLoadStoreAttr*>(info);

  RUNTIME_EX_ASSERT(
      img_attr != nullptr,
      "Uniform attribute: " + attr_name + " is not an image load store attribute.");

  return img_attr;
}

bool GLShader::hasUniformAttribute(const std::string& attr_name) const {
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : builders_) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    if (reflection.hasUniformBufferAttr(attr_name)) {
      return true;
    }
  }
  return false;
}

namespace {
// TODO (scb) I want to remove the getTarget() method from the texture
// and ideally not worry about it here. Can this be reworked to eliminate
// it? Need to compare this to managing Descriptors and combined image samplers in
// Vulkan
void bind_texture_sampler_resource(const std::string& attr_name,
                                   UniformSamplerAttr* sampler_attr,
                                   GLenum target,
                                   GLuint id) {
  RUNTIME_EX_ASSERT(sampler_attr->size == 1,
                    "The sampler attribute \"" + attr_name + "\" is an array of size " +
                        std::to_string(sampler_attr->size) +
                        " and must be set using a vector, not a single texture resource");

  RUNTIME_EX_ASSERT(sampler_attr->target == target,
                    "Attr mismatch. Sampler expects a " +
                        std::to_string(static_cast<int>(sampler_attr->target)) +
                        " but the texture is a " +
                        std::to_string(static_cast<int>(target)));
  sampler_attr->setAttr((void*)(&id), 1);
}

}  // namespace

void GLShader::setSamplerAttribute(const std::string& attr_name,
                                   const Texture2d* texture) {
  auto sampler_attr = validateSamplerAttr(attr_name);
  auto& gl_context = getOpenGLContextNonConst(this);
  auto gl_texture = static_cast<const GLTexture2d*>(texture);
  bind_texture_sampler_resource(
      attr_name, sampler_attr, gl_texture->getTarget(), texture->getResourceHandle());
  // need to update the bind state according to the
  // glActiveTexture(...), glBindTextureUnit(...) & glBindTexture(...)
  // done in the above bindTextureSamplerRsrc() call
  // TODO(croot): this changes the state under the nose
  // of the user, which is not ideal. It's better to
  // handle active texture unit state in GLBindState
  // and allow the user to control
  gl_context.unbindAllTextureResources();
  gl_context.bindTexture2d(texture);
}

void GLShader::setSamplerAttribute(const std::string& attr_name,
                                   const Texture2dArray* texture_array) {
  auto sampler_attr = validateSamplerAttr(attr_name);
  auto& gl_context = getOpenGLContextNonConst(this);
  auto gl_texture_array = static_cast<const GLTexture2dArray*>(texture_array);
  bind_texture_sampler_resource(attr_name,
                                sampler_attr,
                                gl_texture_array->getTarget(),
                                texture_array->getResourceHandle());

  // need to update the bind state according to the
  // glActiveTexture(...), glBindTextureUnit(...) & glBindTexture(...)
  // done in the above bindTextureSamplerRsrc() call
  // TODO(croot): this changes the state under the nose
  // of the user, which is not ideal. It's better to
  // handle active texture unit state in GLBindState
  // and allow the user to control
  gl_context.unbindAllTextureResources();
  gl_context.bindTexture2dArray(texture_array);
}

void GLShader::setSamplerArrayAttribute(const std::string& attr_name,
                                        const std::vector<Texture2d*>& textures) {
  auto sampler_attr = validateSamplerAttr(attr_name);

  RUNTIME_EX_ASSERT(
      textures.size(),
      "The texture array to set sampler attribute \"" + attr_name + "\" is empty.");
  RUNTIME_EX_ASSERT(sampler_attr->size >= static_cast<int>(textures.size()),
                    "The sampler attribute \"" + attr_name + "\" is of size " +
                        std::to_string(sampler_attr->size) +
                        " and the number of textures to set is " +
                        std::to_string(textures.size()) +
                        ". The number of textures must be less than or equal to the "
                        "sampler array size.");

  std::vector<GLuint> rsrcIds(textures.size());
  for (size_t i = 0; i < textures.size(); ++i) {
    auto gl_texture = static_cast<GLTexture2d*>(textures[i]);
    RUNTIME_EX_ASSERT(sampler_attr->target == gl_texture->getTarget(),
                      "Attr mismatch. Sampler expects a " +
                          std::to_string(static_cast<int>(sampler_attr->target)) +
                          " target but at least one texture in the texture array is a " +
                          std::to_string(static_cast<int>(gl_texture->getTarget())) +
                          ".");
    rsrcIds[i] = textures[i]->getResourceHandle();
  }
  sampler_attr->setAttr((void*)&rsrcIds[0], textures.size());

  // need to update the bind state according to the
  // glActiveTexture(...), glBindTextureUnit(...) & glBindTexture(...)
  // done in the above setAttr() call
  // TODO(croot): this changes the state under the nose
  // of the user, which is not ideal. It's better to
  // handle active texture unit state in GLBindState
  // and allow the user to control
  auto& gl_context = getOpenGLContextNonConst(this);
  gl_context.unbindAllTextureResources();
  gl_context.bindTexture2d(textures.back());
}

void GLShader::setSamplerArrayAttribute(
    const std::string& attr_name,
    const std::vector<Texture2dArray*>& texture_arrays) {
  auto sampler_attr = validateSamplerAttr(attr_name);

  RUNTIME_EX_ASSERT(
      texture_arrays.size(),
      "The texture array to set sampler attribute \"" + attr_name + "\" is empty.");
  RUNTIME_EX_ASSERT(sampler_attr->size >= static_cast<int>(texture_arrays.size()),
                    "The sampler attribute \"" + attr_name + "\" is of size " +
                        std::to_string(sampler_attr->size) +
                        " and the number of textures to set is " +
                        std::to_string(texture_arrays.size()) +
                        ". The number of textures must be less than or equal to the "
                        "sampler array size.");

  std::vector<GLuint> rsrcIds(texture_arrays.size());
  for (size_t i = 0; i < texture_arrays.size(); ++i) {
    auto gl_texture_array = static_cast<GLTexture2dArray*>(texture_arrays[i]);
    RUNTIME_EX_ASSERT(
        sampler_attr->target == gl_texture_array->getTarget(),
        "Attr mismatch. Sampler expects a " +
            std::to_string(static_cast<int>(sampler_attr->target)) +
            " target but at least one texture in the texture array is a " +
            std::to_string(static_cast<int>(gl_texture_array->getTarget())) + ".");
    rsrcIds[i] = texture_arrays[i]->getResourceHandle();
  }
  sampler_attr->setAttr((void*)&rsrcIds[0], texture_arrays.size());

  // need to update the bind state according to the
  // glActiveTexture(...), glBindTextureUnit(...) & glBindTexture(...)
  // done in the above bindTextureSamplerRsrc() call
  // TODO(croot): this changes the state under the nose
  // of the user, which is not ideal. It's better to
  // handle active texture unit state in GLBindState
  // and allow the user to control
  auto& glContext = getOpenGLContextNonConst(this);
  glContext.unbindAllTextureResources();
  glContext.bindTexture2dArray(texture_arrays.back());
}

void GLShader::setSamplerTextureImageUnit(const std::string& attr_name,
                                          const uint32_t start_tex_img_unit) {
  auto sampler_attr = validateSamplerAttr(attr_name);

  RUNTIME_EX_ASSERT(
      sampler_attr->size == 1,
      "The sampler attribute \"" + attr_name + "\" is an array of size " +
          std::to_string(sampler_attr->size) +
          " and its image unit must be set using setSamplerArrayTextureImageUnit()");

  sampler_attr->setTexImgUnit(GL_TEXTURE0 + start_tex_img_unit);
}

uint32_t GLShader::setSamplerArrayTextureImageUnit(const std::string& attr_name,
                                                   const uint32_t start_tex_img_unit,
                                                   const int num_elems_to_set) {
  auto samplerAttr = validateSamplerAttr(attr_name);
  GLenum result =
      samplerAttr->setTexImgUnit(GL_TEXTURE0 + start_tex_img_unit, num_elems_to_set);
  return static_cast<uint32_t>(result) - static_cast<uint32_t>(GL_TEXTURE0);
}

void GLShader::setImageLoadStoreAttribute(const std::string& attr_name,
                                          const Texture2d* texture,
                                          const int layer_idx) {
  auto img_attr = validateImageLoadStoreAttr(attr_name);

  // TODO(croot): validate compatability between the texture/texture array/texture
  // cube/texture rect object's internal format and num samples
  RUNTIME_EX_ASSERT(img_attr->size == 1,
                    "The image load store attribute \"" + attr_name +
                        "\" is an array of size " + std::to_string(img_attr->size) +
                        " and must be set using a vector, not a single texture resource");

  auto gl_texture = static_cast<const GLTexture2d*>(texture);
  RUNTIME_EX_ASSERT(
      img_attr->format == gl_texture->getInternalFormat(),
      "Attr mismatch. Image load store attr \"" + attr_name + "\" expects a " +
          std::to_string(static_cast<int>(img_attr->format)) +
          " formatted image but the image rsrc has a " +
          std::to_string(static_cast<int>(gl_texture->getInternalFormat())) + " format.");

  GLuint id = texture->getResourceHandle();
  img_attr->setAttr((void*)(&id), 1, false, layer_idx);
}

void GLShader::setImageLoadStoreAttribute(const std::string& attr_name,
                                          const Texture2dArray* texture_array,
                                          const int layer_idx) {
  auto img_attr = validateImageLoadStoreAttr(attr_name);

  RUNTIME_EX_ASSERT(img_attr->size == 1,
                    "The image load store attribute \"" + attr_name +
                        "\" is an array of size " + std::to_string(img_attr->size) +
                        " and must be set using a vector, not a single texture resource");

  auto gl_texture_array = static_cast<const GLTexture2dArray*>(texture_array);
  RUNTIME_EX_ASSERT(
      img_attr->format == gl_texture_array->getInternalFormat(),
      "Attr mismatch. Image load store attr \"" + attr_name + "\" expects a " +
          std::to_string(static_cast<int>(img_attr->format)) +
          " formatted image but the image rsrc has a " +
          std::to_string(static_cast<int>(gl_texture_array->getInternalFormat())) +
          " format.");

  GLuint id = texture_array->getResourceHandle();
  img_attr->setAttr((void*)(&id), 1, true, layer_idx);
}

void GLShader::setImageLoadStoreAttribute(const std::string& attr_name,
                                          const std::vector<Texture2d*>& textures) {
  auto img_attr = validateImageLoadStoreAttr(attr_name);

  // TODO(croot): validate compatability between the texture/texture array/texture
  // cube/texture rect object's internal format and num samples

  RUNTIME_EX_ASSERT(img_attr->size == static_cast<int>(textures.size()),
                    "Array sizes do not match. Cannot set an array of image load store "
                    "attributes. The \"" +
                        attr_name + "\" shader attribute is size " +
                        std::to_string(img_attr->size) +
                        " and the size of the vector of textures is size " +
                        std::to_string(textures.size()));

  std::vector<GLuint> ids;
  for (auto& texture : textures) {
    auto gl_texture = static_cast<GLTexture2d*>(texture);
    RUNTIME_EX_ASSERT(
        img_attr->format == gl_texture->getInternalFormat(),
        "Attr mismatch. Image load store attr \"" + attr_name + "\" expects a " +
            std::to_string(static_cast<int>(img_attr->format)) +
            " formatted image but the image rsrc has a " +
            std::to_string(static_cast<int>(gl_texture->getInternalFormat())) +
            " format.");
    ids.push_back(texture->getResourceHandle());
  }
  img_attr->setAttr((void*)(&ids[0]), textures.size(), false, 0);
}

void GLShader::setImageLoadStoreImageUnit(const std::string& attr_name,
                                          const uint32_t start_img_unit) {
  auto img_attr = validateImageLoadStoreAttr(attr_name);
  img_attr->setImgUnit((GLint)start_img_unit, img_attr->size);
}

void GLShader::bindShaderStorageBufferToBlock(const std::string& block_name,
                                              const Buffer* ssbo) {
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : builders_) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    auto buffer_binding = reflection.getShaderStorageBufferBinding(block_name);
    if (buffer_binding >= 0) {
      MAPD_CHECK_GL_ERROR(glBindBufferBase(
          GL_SHADER_STORAGE_BUFFER, buffer_binding, ssbo->getResourceHandle()));
      return;
    }
  }
  RUNTIME_EX_ASSERT(false,
                    "Shader Storage Block '" + block_name +
                        "' does not exist in shader. Cannot get binding.");
}

bool GLShader::hasVertexAttribute(const std::string& attr_name) const {
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : builders_) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    if (reflection.hasVertexAttr(attr_name)) {
      return true;
    }
  }
  return false;
}

uint32_t GLShader::getVertexAttributeLocation(const std::string& attr_name) const {
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : builders_) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    if (reflection.hasVertexAttr(attr_name)) {
      return (uint32_t)reflection.getVertexAttrLocation(attr_name);
    }
  }
  RUNTIME_EX_ASSERT(false,
                    "Attribute '" + attr_name +
                        "' does not exist in shader. Cannot get attribute location.");
}

const ShaderReflection::BufferAttrInfo& GLShader::getUniformBlockAttrInfo(
    const std::string& attr_name) const {
  // @TODO(se) this method can be simplified when we pass the builder/set index in
  // for now we search all the builders for this Shader until we find the attr
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : builders_) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    auto const& ai = reflection.getUniformBufferAttr(attr_name);
    if (ai.binding >= 0) {
      return ai;
    }
  }
  CHECK(false) << "Failed to find Uniform Block AttrInfo for '" << attr_name << "'";
  static ShaderReflection::BufferAttrInfo avoid_warning;
  return avoid_warning;
}

}  // namespace GL
}  // namespace GfxDriver
