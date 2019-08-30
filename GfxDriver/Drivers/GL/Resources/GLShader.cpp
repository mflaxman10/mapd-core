#include "GLShader.h"
#include "GLShaderAttrInfo.h"
#include "GLShaderBlockLayout.h"

#include "../GLResourceManager.h"
#include "../MapDGL.h"
#include "../OpenGLContext.h"

#include "Utils.h"

#include <spirv_cross/spirv_glsl.hpp>
#include <spirv_cross/spirv_parser.hpp>

#include <GfxDriver/ShaderCompiler/SpirvArtifacts.h>

#include <boost/algorithm/string/predicate.hpp>

using namespace gl;

namespace GfxDriver {
namespace GL {

GLShader::CompileResult GLShader::_linkProgram(const GLuint programId) {
  GLint linked;
  std::string error_string;

  MAPD_CHECK_GL_ERROR(glLinkProgram(programId));
  MAPD_CHECK_GL_ERROR(glGetProgramiv(programId, GL_LINK_STATUS, &linked));
  if (!linked) {
    GLint log_length;
    MAPD_CHECK_GL_ERROR(glGetProgramiv(programId, GL_INFO_LOG_LENGTH, &log_length));
    if (log_length > 0) {
      error_string.resize(log_length);
      MAPD_CHECK_GL_ERROR(
          glGetProgramInfoLog(programId, log_length, nullptr, &error_string[0]));
    }
  }

  return {linked, error_string};
}

// TODO(croot): move strsplit() functions into a string utility somewhere
static std::vector<std::string>& strsplit(const std::string& s,
                                          const char delim,
                                          std::vector<std::string>& elems) {
  std::stringstream ss(s);
  std::string item;
  while (std::getline(ss, item, delim)) {
    if (item.length()) {
      elems.push_back(item);
    }
  }
  return elems;
}

static std::vector<std::string> strsplit(const std::string& s, const char delim) {
  std::vector<std::string> elems;
  strsplit(s, delim, elems);
  return elems;
}

GLShader::GLShader(const DeviceContext& deviceCtx)
    : Resource(deviceCtx, ResourceType::kShader)
    , _vertShaderId(0)
    , _geomShaderId(0)
    , _fragShaderId(0)
    , _programId(0) {}

GLShader::~GLShader() {
  cleanupResource();
}

#define TEST_GLSL_FALLBACK 0
GLShader::CompileResult GLShader::_compileShader(ShaderManager::Builder& builder) {
  gl::GLuint id;
  switch (builder.getShaderStage()) {
    case ShaderStage::kVertex:
      MAPD_CHECK_GL_ERROR(_vertShaderId = glCreateShader(GL_VERTEX_SHADER));
      id = _vertShaderId;
      break;
    case ShaderStage::kFragment:
      MAPD_CHECK_GL_ERROR(_fragShaderId = glCreateShader(GL_FRAGMENT_SHADER));
      id = _fragShaderId;
      break;
    case ShaderStage::kGeometry:
      MAPD_CHECK_GL_ERROR(_geomShaderId = glCreateShader(GL_GEOMETRY_SHADER));
      id = _geomShaderId;
      break;
    case ShaderStage::kTessControl:
    case ShaderStage::kTessEval:
    case ShaderStage::kCompute:
      CHECK(false);
  }

  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();

  if (shader_mgr.isSpirvEnabled()) {
    // compile and cache spirv binary (undecorated)
    auto spirv = shader_mgr.buildSpirv(builder);
    auto entry_point = builder.getEntryPoint();
    CHECK(!spirv.empty());

    // decorate for this Shader
    shader_redecorator_.redecorate(spirv, shader_mgr.getReflection(builder));

    // pass to GL
#if TEST_GLSL_FALLBACK == 0
    MAPD_CHECK_GL_ERROR(glShaderBinary(1,
                                       &id,
                                       GL_SHADER_BINARY_FORMAT_SPIR_V,
                                       (void*)spirv.data(),
                                       static_cast<GLsizei>(spirv.size() * 4)));
    MAPD_CHECK_GL_ERROR(glSpecializeShaderARB(
        id, entry_point.empty() ? "main" : entry_point.c_str(), 0, nullptr, nullptr));
  } else {  // comment out this line and enable #if below to test fallback
    // Compile GLSL string
    auto glsl_source = shader_mgr.buildGlsl(builder);
#else  // TEST_GLSL_FALLBACK
    // Fallback for using OpenGL without spir-v support. Use spirv-cross to take
    // the layout decorated spirv back to GLSL and feed that to OpenGL.
    spirv_cross::CompilerGLSL glsl(std::move(spirv_t(spirv)));
    spirv_cross::CompilerGLSL::Options options;
    // These happen to be the default options. Set them anyway in case that changes
    options.version = 450;
    options.es = false;
    options.vulkan_semantics = false;
    glsl.set_common_options(options);
    std::string glsl_source(glsl.compile());
#endif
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

void GLShader::_initResource(const std::string& resourceTrackingString,
                             ShaderManager::BuilderShPtrVector& builders) {
  shader_redecorator_.initialize(false /* OpenGL */, resourceTrackingString);

  _builderPtrs = builders;
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto builder : builders) {
    if (builder != nullptr) {
      auto compile_result = _compileShader(*builder);
      if (!compile_result.first) {
        _cleanupResource();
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
    MAPD_CHECK_GL_ERROR((_programId = glCreateProgram()));
    RUNTIME_EX_ASSERT(_programId != 0,
                      "An error occurred trying to create a shader program");

    MAPD_CHECK_GL_ERROR(glAttachShader(_programId, _vertShaderId));
    MAPD_CHECK_GL_ERROR(glAttachShader(_programId, _fragShaderId));
    if (_geomShaderId) {
      MAPD_CHECK_GL_ERROR(glAttachShader(_programId, _geomShaderId));
    }

    auto link_result = _linkProgram(_programId);
    if (!link_result.first) {
// clean out the shader references
#ifndef NDEBUG
      for (auto builder : builders) {
        if (builder != nullptr) {
          shader_mgr.saveArtifacts(*builder);
        }
      }
#endif
      _cleanupResource();
      THROW_RUNTIME_EX("Error linking shader program: " + link_result.second);
    }
  }

  auto myRsrc = getSharedResourceFromTypePtr(this);
  CHECK(myRsrc && myRsrc.get() == this);

  _setupUniformBlocksAndAttrs(myRsrc);
  _setupShaderStorageBlocksAndAttrs(myRsrc);

  _setUsable();
}

void GLShader::_clone(GLShader& dest) {
  CHECK_GT(_builderPtrs.size(), 0u);
  DeviceContext::ContextGuard ctx_guard(&dest.getDeviceContext(), true);
  dest._initResource(dest.getTrackingData().origin, _builderPtrs);
}

void GLShader::_setupUniformBlocksAndAttrs(GLShaderShPtr& myRsrcPtr) {
  GLint numAttrs;
  GLchar attrName[512];
  GLint attrType;
  GLint attrSz;
  GLuint attrLoc;

  UniformBlockAttrMap uniform_block_attrs;

  // setup the uniform blocks
  uniform_block_attrs.clear();
  MAPD_CHECK_GL_ERROR(glGetProgramiv(_programId, GL_ACTIVE_UNIFORM_BLOCKS, &numAttrs));
  std::set<GLuint> uniformBlockAttrIndices;

  // capture bindings as we initially index the blocks
  std::vector<GLint> block_index_to_binding(numAttrs);

  for (GLint i = 0; i < numAttrs; ++i) {
    MAPD_CHECK_GL_ERROR(
        glGetActiveUniformBlockName(_programId, i, 512, nullptr, attrName));
    std::string attrBlockName(attrName);

    GLint bufferSize = -1;
    MAPD_CHECK_GL_ERROR(glGetActiveUniformBlockiv(
        _programId, i, GL_UNIFORM_BLOCK_DATA_SIZE, &bufferSize));

    GLint activeBlockUniforms;
    MAPD_CHECK_GL_ERROR(glGetActiveUniformBlockiv(
        _programId, i, GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS, &activeBlockUniforms));

    std::vector<GLint> activeBlockUniformIndices(activeBlockUniforms);
    MAPD_CHECK_GL_ERROR(glGetActiveUniformBlockiv(_programId,
                                                  i,
                                                  GL_UNIFORM_BLOCK_ACTIVE_UNIFORM_INDICES,
                                                  &activeBlockUniformIndices[0]));

    // fetch the binding
    GLint bufferBinding = -1;
    MAPD_CHECK_GL_ERROR(glGetActiveUniformBlockiv(
        _programId, i, GL_UNIFORM_BLOCK_BINDING, &bufferBinding));
    CHECK(bufferBinding >= 0);

    // insert in local index-to-binding map which we'll need later
    block_index_to_binding[i] = bufferBinding;

    // TODO(croot): support different layouts for shader blocks. I don't think there's
    // a way to query this using the program introspection API, so we'll need to parse
    // the shader's source code. Right now, hard-coding STD140 for QueryRenderer

    // TODO(croot): I think we'll need to add the order the attributes are added to
    // the shader block layout by parsing the block as well, so we'll need to manually
    // parse the block code
    auto blockItr = uniform_block_attrs.insert(
        make_pair(attrBlockName,
                  std::make_unique<UniformBlockAttrInfo>(
                      myRsrcPtr, attrBlockName, bufferSize, bufferBinding)));

    blockItr.first->second->blockLayoutPtr->beginAddingAttrs();

    for (GLint j = 0; j < activeBlockUniforms; ++j) {
      uniformBlockAttrIndices.insert(activeBlockUniformIndices[j]);
    }
  }

  // set up the uniform block attrs
  _uniformAttrs.clear();
  MAPD_CHECK_GL_ERROR(glGetProgramiv(_programId, GL_ACTIVE_UNIFORMS, &numAttrs));

  for (GLuint i = 0; i < static_cast<GLuint>(numAttrs); ++i) {
    MAPD_CHECK_GL_ERROR(glGetActiveUniformName(_programId, i, 512, nullptr, attrName));

    std::string attrFullNameStr;
    if (getOpenGLContext(this).getResourceManager().getShaderManager().isSpirvEnabled()) {
      // OpenGL spirv using NVidia's driver retains the block name while standard OpenGL
      // does not. If we intend to keep this workaround long term it will need to be
      // validated against other drivers since the opengl_spirv extensiondoes not mandate
      // any specific behavior in this regard (spirv doesn't require any decorators)
      std::string tempName(attrName);
      std::size_t pos = tempName.find(".");
      if (pos != tempName.npos) {
        attrFullNameStr = tempName.substr(pos + 1);
      } else {
        // since all uniforms should be in buffers is this an error?
        attrFullNameStr = tempName;
      }
    } else {
      attrFullNameStr = attrName;
    }

    if (boost::algorithm::ends_with(attrFullNameStr, "[0]")) {
      attrFullNameStr.erase(attrFullNameStr.size() - 3, 3);
    }

    MAPD_CHECK_GL_ERROR(
        glGetActiveUniformsiv(_programId, 1, &i, GL_UNIFORM_TYPE, &attrType));
    MAPD_CHECK_GL_ERROR(
        glGetActiveUniformsiv(_programId, 1, &i, GL_UNIFORM_SIZE, &attrSz));

    if (uniformBlockAttrIndices.erase(i) > 0) {
      std::vector<std::string> dotSepNames = strsplit(attrFullNameStr, '.');
      RUNTIME_EX_ASSERT(
          dotSepNames.size() <= 2,
          "Only one level of structs supported in UBOs (" + attrFullNameStr + ")");

      // get the block index for this element
      GLint blockIndex = -1;
      MAPD_CHECK_GL_ERROR(
          glGetActiveUniformsiv(_programId, 1, &i, GL_UNIFORM_BLOCK_INDEX, &blockIndex));

      // and hence the binding for the block it's in
      CHECK(blockIndex >= 0 && blockIndex < (int)block_index_to_binding.size());
      GLint bufferBinding = block_index_to_binding[blockIndex];

      // simon.eves 12/14/18
      // this is ugly AF, but I refuse to add any more data structures
      // and *absolutely* refuse to add a boost::multi_index, so instead
      // of the previous find() in uniform_block_attrs by name, we loop
      // to find which uniform block has this binding value
      auto blockItr = uniform_block_attrs.begin();
      while (blockItr != uniform_block_attrs.end() &&
             blockItr->second->bufferBinding != bufferBinding) {
        blockItr++;
      }
      RUNTIME_EX_ASSERT(blockItr != uniform_block_attrs.end(),
                        "Could not find uniform block with binding " +
                            std::to_string(bufferBinding) + " (" + attrFullNameStr + ")");

      // handle one level of structs
      auto attrMemberNameStr = dotSepNames[0];
      if (dotSepNames.size() == 2) {
        attrMemberNameStr += "." + dotSepNames[1];
      }

      // TODO(croot): it turns out adding attrs to the block in their location order is
      // not the right order the attrs are defined in the block
      // we may need to parse the block in the src line-by-line to get the right order
      blockItr->second->addActiveAttr(
          attrMemberNameStr, static_cast<GLenum>(attrType), attrSz, i);
    } else if (attrFullNameStr.substr(0, 3) == "gl_") {
      // nVidia seems to present gl_SamplePositions as a uniform
      // ignore
    } else {
      attrLoc =
          MAPD_CHECK_GL_ERROR(glGetUniformLocation(_programId, attrFullNameStr.c_str()));

      _uniformAttrs.insert(make_pair(
          attrFullNameStr,
          createUniformAttrInfoPtr(static_cast<GLenum>(attrType), attrSz, attrLoc)));
    }
  }

  // verify that the uniform block was build properly
  for (const auto& uniformBlockItr : uniform_block_attrs) {
    uniformBlockItr.second->blockLayoutPtr->endAddingAttrs();
    CHECK(static_cast<size_t>(uniformBlockItr.second->bufferSize) ==
          uniformBlockItr.second->blockLayoutPtr->getNumBytesInBlock())
        << uniformBlockItr.second->blockName << ": " << uniformBlockItr.second->bufferSize
        << " != " << uniformBlockItr.second->blockLayoutPtr->getNumBytesInBlock();
  }

  // create the uniform blocks for the shader's own parameters
  for (const auto& uba : uniform_block_attrs) {
    // get the info
    const auto& info = uba.second;
    uint64_t bufferSize = static_cast<uint64_t>(info->bufferSize);
    GLint bufferBinding = info->bufferBinding;

    // round up the required size to the UBO alignment for the device
    // otherwise the UBO creation will throw a warning
    uint64_t uboAlignment = GLShaderBlockLayout::getUniformBufferAlignmentBytes();
    uint64_t actualBufferSize =
        ((bufferSize + uboAlignment - 1) / uboAlignment) * uboAlignment;

    // create the UBO and add its ShPtr and binding index to the map
    _uniformBlocks[bufferBinding] =
        getOpenGLContext(this).getResourceManager().createUniformBuffer(actualBufferSize);
  }
}

void GLShader::_setupShaderStorageBlocksAndAttrs(GLShaderShPtr& myRsrcPtr) {
  GLint numAttrs;
  GLchar attrName[512];

  // setup the shader storage blocks
  _shaderStorageBlockAttrs.clear();
  std::map<GLint, std::string> shaderStorageBlockAttrIndices;
  MAPD_CHECK_GL_ERROR(glGetProgramInterfaceiv(
      _programId, GL_SHADER_STORAGE_BLOCK, GL_ACTIVE_RESOURCES, &numAttrs));

  for (GLint i = 0; i < numAttrs; ++i) {
    // get block name
    MAPD_CHECK_GL_ERROR(glGetProgramResourceName(
        _programId, GL_SHADER_STORAGE_BLOCK, i, 512, nullptr, attrName));
    std::string attrBlockName(attrName);

    // get block stats
    const GLenum properties[3] = {
        GL_BUFFER_BINDING, GL_BUFFER_DATA_SIZE, GL_NUM_ACTIVE_VARIABLES};
    GLint values[3];
    MAPD_CHECK_GL_ERROR(glGetProgramResourceiv(
        _programId, GL_SHADER_STORAGE_BLOCK, i, 3, properties, 3, nullptr, values));
    GLint bufferBinding = values[0];
    GLint bufferSize = values[1];
    GLint numActiveVariables = values[2];

    // get active variables
    std::vector<GLint> activeVariableIndices(numActiveVariables);
    const GLenum properties2[1] = {GL_ACTIVE_VARIABLES};
    MAPD_CHECK_GL_ERROR(glGetProgramResourceiv(_programId,
                                               GL_SHADER_STORAGE_BLOCK,
                                               i,
                                               1,
                                               properties2,
                                               numActiveVariables,
                                               nullptr,
                                               &activeVariableIndices[0]));

    // store
    auto blockItr = _shaderStorageBlockAttrs.insert(
        make_pair(attrBlockName,
                  std::make_unique<ShaderStorageBlockAttrInfo>(
                      myRsrcPtr, attrBlockName, bufferSize, bufferBinding)));

    // start adding block elements
    blockItr.first->second->blockLayoutPtr->beginAddingAttrs();

    // map variable index to block name
    for (GLint j = 0; j < numActiveVariables; ++j) {
      shaderStorageBlockAttrIndices[activeVariableIndices[j]] = attrBlockName;
    }
  }

  // set up the shader storage block attrs
  for (const auto& indexItr : shaderStorageBlockAttrIndices) {
    GLint bufferVariableIndex = indexItr.first;
    std::string blockName = indexItr.second;

    // get name
    MAPD_CHECK_GL_ERROR(glGetProgramResourceName(
        _programId, GL_BUFFER_VARIABLE, bufferVariableIndex, 512, nullptr, attrName));

    std::string attrNameStr;
    if (getOpenGLContext(this).getResourceManager().getShaderManager().isSpirvEnabled()) {
      // OpenGL spirv using NVidia's driver retains the block name while standard OpenGL
      // does not. If we intend to keep this workaround long term it will need to be
      // validated against other drivers since the opengl_spirv extensiondoes not mandate
      // any specific behavior in this regard (spirv doesn't require any decorators)
      std::string tempName(attrName);
      std::size_t pos = tempName.find(".");
      if (pos != tempName.npos) {
        attrNameStr = tempName.substr(pos + 1);
      } else {
        // since all uniforms should be in buffers is this an error?
        attrNameStr = tempName;
      }
    } else {
      attrNameStr = attrName;
    }

    // get type and size
    const GLenum properties3[2] = {GL_TYPE, GL_ARRAY_SIZE};
    GLint values[2];
    MAPD_CHECK_GL_ERROR(glGetProgramResourceiv(_programId,
                                               GL_BUFFER_VARIABLE,
                                               bufferVariableIndex,
                                               2,
                                               properties3,
                                               2,
                                               nullptr,
                                               values));
    GLenum attrType = (GLenum)values[0];
    GLint attrSz = values[1];

    // split the name
    // we don't care about the first part which is the top level array name
    // just pick a convention for this in the shader code and stick to it
    // "a" or "values" or whatever
    std::vector<std::string> dotSepNames = strsplit(attrNameStr, '.');

    // TODO(croot): handle blocks within blocks?
    RUNTIME_EX_ASSERT(dotSepNames.size() == 2,
                      "Currently not supporting shader blocks within shader blocks.");

    auto blockItr = _shaderStorageBlockAttrs.find(blockName);
    RUNTIME_EX_ASSERT(blockItr != _shaderStorageBlockAttrs.end(),
                      "Could not find shader storage block " + blockName + " in shader.");

    // add element
    blockItr->second->addActiveAttr(
        dotSepNames[1], attrType, attrSz, bufferVariableIndex);
  }

  // verify that the SSBO was built properly
  for (const auto& shaderStorageBlockItr : _shaderStorageBlockAttrs) {
    shaderStorageBlockItr.second->blockLayoutPtr->endAddingAttrs();
    // NOTE(adb): it is possible that the buffer size returned by GL does not match the
    // computed number of bytes in the block -- but the buffer should at least be larger
    // than the number of bytes in the block.
    CHECK_GE(static_cast<size_t>(shaderStorageBlockItr.second->bufferSize),
             shaderStorageBlockItr.second->blockLayoutPtr->getNumBytesInBlock())
        << shaderStorageBlockItr.second->blockName << ": "
        << shaderStorageBlockItr.second->bufferSize
        << " != " << shaderStorageBlockItr.second->blockLayoutPtr->getNumBytesInBlock();
  }
}

void GLShader::_cleanupResource() {
  if (_vertShaderId) {
    MAPD_CHECK_GL_ERROR(glDeleteShader(_vertShaderId));
  }

  if (_geomShaderId) {
    MAPD_CHECK_GL_ERROR(glDeleteShader(_geomShaderId));
  }

  if (_fragShaderId) {
    MAPD_CHECK_GL_ERROR(glDeleteShader(_fragShaderId));
  }

  if (_programId) {
    MAPD_CHECK_GL_ERROR(glDeleteProgram(_programId));
  }

  _makeEmpty();
}

void GLShader::_makeEmpty() {
  _builderPtrs.clear();
  _uniformAttrs.clear();
  _vertShaderId = 0;
  _geomShaderId = 0;
  _fragShaderId = 0;
  _programId = 0;
  shader_redecorator_.clear();
}

UniformAttrInfo* GLShader::_validateAttr(const std::string& attrName) {
  validateUsability(__FILE__, __LINE__);

  auto itr = _uniformAttrs.find(attrName);

  // TODO(croot): check if bound
  RUNTIME_EX_ASSERT(
      itr != _uniformAttrs.end(),
      "Uniform attribute \"" + attrName + "\" is not defined in the shader.");

  return itr->second.get();
}

UniformSamplerAttr* GLShader::_validateSamplerAttr(const std::string& attrName) {
  UniformAttrInfo* info = _validateAttr(attrName);
  UniformSamplerAttr* samplerAttr = dynamic_cast<UniformSamplerAttr*>(info);

  RUNTIME_EX_ASSERT(samplerAttr != nullptr,
                    "Uniform attribute: " + attrName + " is not a sampler attribute.");

  return samplerAttr;
}

UniformImageLoadStoreAttr* GLShader::_validateImageLoadStoreAttr(
    const std::string& attrName) {
  UniformAttrInfo* info = _validateAttr(attrName);
  UniformImageLoadStoreAttr* imgAttr = dynamic_cast<UniformImageLoadStoreAttr*>(info);

  RUNTIME_EX_ASSERT(
      imgAttr != nullptr,
      "Uniform attribute: " + attrName + " is not an image load store attribute.");

  return imgAttr;
}

ShaderStorageBlockAttrInfo* GLShader::_validateShaderStorageBlockAttr(
    const std::string& blockName,
    const GLShaderStorageBufferShPtr& ssbo) {
  validateUsability(__FILE__, __LINE__);

  auto itr = _shaderStorageBlockAttrs.find(blockName);

  // TODO(croot): check if bound
  RUNTIME_EX_ASSERT(
      itr != _shaderStorageBlockAttrs.end(),
      "Shader storage block \"" + blockName + "\" is not defined in the shader.");

  RUNTIME_EX_ASSERT(ssbo != nullptr,
                    "Shader storage buffer object is null. Cannot bind it to the block " +
                        blockName + ".");

  DeviceContext* deviceCtx = DeviceContext::getCurrentThreadDevice();

  // this should've already passed via the validateUsability() method above.
  CHECK(deviceCtx);
  OpenGLContext* glContext = dynamic_cast<OpenGLContext*>(deviceCtx);
  RUNTIME_EX_ASSERT(glContext->getBoundShaderStorageBuffer() == ssbo,
                    "The shader storage buffer object is not currently bound to the "
                    "active renderer. Bind the SSBO first.");

  return itr->second.get();
}

bool GLShader::hasUniformAttribute(const std::string& attrName) {
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : _builderPtrs) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    if (reflection.hasUniformBufferAttr(attrName)) {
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
void bindTextureSamplerRsrc(const std::string& attrName,
                            UniformSamplerAttr* samplerAttr,
                            GLenum target,
                            GLuint id) {
  RUNTIME_EX_ASSERT(samplerAttr->size == 1,
                    "The sampler attribute \"" + attrName + "\" is an array of size " +
                        std::to_string(samplerAttr->size) +
                        " and must be set using a vector, not a single texture resource");

  RUNTIME_EX_ASSERT(samplerAttr->target == target,
                    "Attr mismatch. Sampler expects a " +
                        std::to_string(static_cast<int>(samplerAttr->target)) +
                        " but the texture is a " +
                        std::to_string(static_cast<int>(target)));
  samplerAttr->setAttr((void*)(&id), 1);
}

}  // namespace

void GLShader::setSamplerAttribute(const std::string& attrName,
                                   const Texture2d* tex2dPtr) {
  UniformSamplerAttr* samplerAttr = _validateSamplerAttr(attrName);
  OpenGLContext& glContext = getOpenGLContextNonConst(this);
  auto glTexture2dPtr = static_cast<const GLTexture2d*>(tex2dPtr);
  bindTextureSamplerRsrc(
      attrName, samplerAttr, glTexture2dPtr->getTarget(), tex2dPtr->getResourceHandle());
  // need to update the bind state according to the
  // glActiveTexture(...), glBindTextureUnit(...) & glBindTexture(...)
  // done in the above bindTextureSamplerRsrc() call
  // TODO(croot): this changes the state under the nose
  // of the user, which is not ideal. It's better to
  // handle active texture unit state in GLBindState
  // and allow the user to control
  glContext.unbindAllTextureResources();
  glContext.bindTexture2d(tex2dPtr);
}

void GLShader::setSamplerAttribute(const std::string& attrName,
                                   const Texture2dArray* tex2dArrayPtr) {
  UniformSamplerAttr* samplerAttr = _validateSamplerAttr(attrName);
  OpenGLContext& glContext = getOpenGLContextNonConst(this);
  bindTextureSamplerRsrc(attrName,
                         samplerAttr,
                         static_cast<const GLTexture2dArray*>(tex2dArrayPtr)->getTarget(),
                         tex2dArrayPtr->getResourceHandle());

  // need to update the bind state according to the
  // glActiveTexture(...), glBindTextureUnit(...) & glBindTexture(...)
  // done in the above bindTextureSamplerRsrc() call
  // TODO(croot): this changes the state under the nose
  // of the user, which is not ideal. It's better to
  // handle active texture unit state in GLBindState
  // and allow the user to control
  glContext.unbindAllTextureResources();
  glContext.bindTexture2dArray(tex2dArrayPtr);
}

void GLShader::setSamplerArrayAttribute(const std::string& attrName,
                                        const std::vector<Texture2d*>& textures) {
  auto samplerAttr = _validateSamplerAttr(attrName);

  RUNTIME_EX_ASSERT(
      textures.size(),
      "The texture array to set sampler attribute \"" + attrName + "\" is empty.");
  RUNTIME_EX_ASSERT(samplerAttr->size >= static_cast<int>(textures.size()),
                    "The sampler attribute \"" + attrName + "\" is of size " +
                        std::to_string(samplerAttr->size) +
                        " and the number of textures to set is " +
                        std::to_string(textures.size()) +
                        ". The number of textures must be less than or equal to the "
                        "sampler array size.");

  std::vector<GLuint> rsrcIds(textures.size());
  for (size_t i = 0; i < textures.size(); ++i) {
    auto glTexture = static_cast<GLTexture2d*>(textures[i]);
    RUNTIME_EX_ASSERT(samplerAttr->target == glTexture->getTarget(),
                      "Attr mismatch. Sampler expects a " +
                          std::to_string(static_cast<int>(samplerAttr->target)) +
                          " target but at least one texture in the texture array is a " +
                          std::to_string(static_cast<int>(glTexture->getTarget())) + ".");
    rsrcIds[i] = textures[i]->getResourceHandle();
  }
  samplerAttr->setAttr((void*)&rsrcIds[0], textures.size());

  // need to update the bind state according to the
  // glActiveTexture(...), glBindTextureUnit(...) & glBindTexture(...)
  // done in the above setAttr() call
  // TODO(croot): this changes the state under the nose
  // of the user, which is not ideal. It's better to
  // handle active texture unit state in GLBindState
  // and allow the user to control
  OpenGLContext& glContext = getOpenGLContextNonConst(this);
  glContext.unbindAllTextureResources();
  glContext.bindTexture2d(textures.back());
}

void GLShader::setSamplerArrayAttribute(
    const std::string& attrName,
    const std::vector<Texture2dArray*>& textureArrays) {
  auto samplerAttr = _validateSamplerAttr(attrName);

  RUNTIME_EX_ASSERT(
      textureArrays.size(),
      "The texture array to set sampler attribute \"" + attrName + "\" is empty.");
  RUNTIME_EX_ASSERT(samplerAttr->size >= static_cast<int>(textureArrays.size()),
                    "The sampler attribute \"" + attrName + "\" is of size " +
                        std::to_string(samplerAttr->size) +
                        " and the number of textures to set is " +
                        std::to_string(textureArrays.size()) +
                        ". The number of textures must be less than or equal to the "
                        "sampler array size.");

  std::vector<GLuint> rsrcIds(textureArrays.size());
  for (size_t i = 0; i < textureArrays.size(); ++i) {
    auto glTextureArray = static_cast<GLTexture2dArray*>(textureArrays[i]);
    RUNTIME_EX_ASSERT(samplerAttr->target == glTextureArray->getTarget(),
                      "Attr mismatch. Sampler expects a " +
                          std::to_string(static_cast<int>(samplerAttr->target)) +
                          " target but at least one texture in the texture array is a " +
                          std::to_string(static_cast<int>(glTextureArray->getTarget())) +
                          ".");
    rsrcIds[i] = textureArrays[i]->getResourceHandle();
  }
  samplerAttr->setAttr((void*)&rsrcIds[0], textureArrays.size());

  // need to update the bind state according to the
  // glActiveTexture(...), glBindTextureUnit(...) & glBindTexture(...)
  // done in the above bindTextureSamplerRsrc() call
  // TODO(croot): this changes the state under the nose
  // of the user, which is not ideal. It's better to
  // handle active texture unit state in GLBindState
  // and allow the user to control
  OpenGLContext& glContext = getOpenGLContextNonConst(this);
  glContext.unbindAllTextureResources();
  glContext.bindTexture2dArray(textureArrays.back());
}

void GLShader::setSamplerTextureImageUnit(const std::string& attrName,
                                          const uint32_t startTexImageUnit) {
  UniformSamplerAttr* samplerAttr = _validateSamplerAttr(attrName);

  RUNTIME_EX_ASSERT(
      samplerAttr->size == 1,
      "The sampler attribute \"" + attrName + "\" is an array of size " +
          std::to_string(samplerAttr->size) +
          " and its image unit must be set using setSamplerArrayTextureImageUnit()");

  samplerAttr->setTexImgUnit(GL_TEXTURE0 + startTexImageUnit);
}

uint32_t GLShader::setSamplerArrayTextureImageUnit(const std::string& attrName,
                                                   const uint32_t startTexImageUnit,
                                                   const int numElemsToSet) {
  UniformSamplerAttr* samplerAttr = _validateSamplerAttr(attrName);
  gl::GLenum result =
      samplerAttr->setTexImgUnit(GL_TEXTURE0 + startTexImageUnit, numElemsToSet);
  return static_cast<uint32_t>(result) - static_cast<uint32_t>(GL_TEXTURE0);
}

void GLShader::setImageLoadStoreAttribute(const std::string& attrName,
                                          const Texture2d* texture,
                                          const int layerIdx) {
  UniformImageLoadStoreAttr* imgAttr = _validateImageLoadStoreAttr(attrName);

  // TODO(croot): validate compatability between the texture/texture array/texture
  // cube/texture rect object's internal format and num samples
  RUNTIME_EX_ASSERT(imgAttr->size == 1,
                    "The image load store attribute \"" + attrName +
                        "\" is an array of size " + std::to_string(imgAttr->size) +
                        " and must be set using a vector, not a single texture resource");

  auto glTexture = static_cast<const GLTexture2d*>(texture);
  RUNTIME_EX_ASSERT(
      imgAttr->format == glTexture->getInternalFormat(),
      "Attr mismatch. Image load store attr \"" + attrName + "\" expects a " +
          std::to_string(static_cast<int>(imgAttr->format)) +
          " formatted image but the image rsrc has a " +
          std::to_string(static_cast<int>(glTexture->getInternalFormat())) + " format.");

  GLuint id = texture->getResourceHandle();
  imgAttr->setAttr((void*)(&id), 1, false, layerIdx);
}

void GLShader::setImageLoadStoreAttribute(const std::string& attrName,
                                          const Texture2dArray* textureArray,
                                          const int layerIdx) {
  UniformImageLoadStoreAttr* imgAttr = _validateImageLoadStoreAttr(attrName);

  RUNTIME_EX_ASSERT(imgAttr->size == 1,
                    "The image load store attribute \"" + attrName +
                        "\" is an array of size " + std::to_string(imgAttr->size) +
                        " and must be set using a vector, not a single texture resource");

  auto glTextureArray = static_cast<const GLTexture2dArray*>(textureArray);
  RUNTIME_EX_ASSERT(
      imgAttr->format == glTextureArray->getInternalFormat(),
      "Attr mismatch. Image load store attr \"" + attrName + "\" expects a " +
          std::to_string(static_cast<int>(imgAttr->format)) +
          " formatted image but the image rsrc has a " +
          std::to_string(static_cast<int>(glTextureArray->getInternalFormat())) +
          " format.");

  GLuint id = textureArray->getResourceHandle();
  imgAttr->setAttr((void*)(&id), 1, true, layerIdx);
}

void GLShader::setImageLoadStoreAttribute(const std::string& attrName,
                                          const std::vector<Texture2d*>& rsrcs) {
  UniformImageLoadStoreAttr* imgAttr = _validateImageLoadStoreAttr(attrName);

  // TODO(croot): validate compatability between the texture/texture array/texture
  // cube/texture rect object's internal format and num samples

  RUNTIME_EX_ASSERT(imgAttr->size == static_cast<int>(rsrcs.size()),
                    "Array sizes do not match. Cannot set an array of image load store "
                    "attributes. The \"" +
                        attrName + "\" shader attribute is size " +
                        std::to_string(imgAttr->size) +
                        " and the size of the vector of textures is size " +
                        std::to_string(rsrcs.size()));

  std::vector<GLuint> ids;
  for (auto& texPtr : rsrcs) {
    auto glTexture = static_cast<GLTexture2d*>(texPtr);
    RUNTIME_EX_ASSERT(
        imgAttr->format == glTexture->getInternalFormat(),
        "Attr mismatch. Image load store attr \"" + attrName + "\" expects a " +
            std::to_string(static_cast<int>(imgAttr->format)) +
            " formatted image but the image rsrc has a " +
            std::to_string(static_cast<int>(glTexture->getInternalFormat())) +
            " format.");

    ids.push_back(texPtr->getResourceHandle());
  }

  imgAttr->setAttr((void*)(&ids[0]), rsrcs.size(), false, 0);
}

void GLShader::setImageLoadStoreImageUnit(const std::string& attrName,
                                          const uint32_t startImgUnit) {
  UniformImageLoadStoreAttr* imgAttr = _validateImageLoadStoreAttr(attrName);
  imgAttr->setImgUnit((GLint)startImgUnit, imgAttr->size);
}

bool GLShader::hasShaderStorageBlock(const std::string& blockName) const {
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : _builderPtrs) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    if (reflection.hasShaderStorageBuffer(blockName)) {
      return true;
    }
  }
  return false;
}

bool GLShader::hasShaderStorageBlockAttribute(const std::string& attrName) const {
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : _builderPtrs) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    if (reflection.hasShaderStorageBufferAttr(attrName)) {
      return true;
    }
  }
  return false;
}

GLShaderBlockLayoutShPtr GLShader::getShaderStorageBlockLayout(
    const std::string& blockName) const {
  const auto itr = _shaderStorageBlockAttrs.find(blockName);

  RUNTIME_EX_ASSERT(
      itr != _shaderStorageBlockAttrs.end(),
      "Shader storage block \"" + blockName + "\" does not exist in shader.");

  return itr->second->blockLayoutPtr;
}

void GLShader::bindShaderStorageBufferToBlock(const std::string& blockName,
                                              const GLShaderStorageBufferShPtr& ssbo) {
  ShaderStorageBlockAttrInfo* blockAttr =
      _validateShaderStorageBlockAttr(blockName, ssbo);
  blockAttr->bindBuffer(ssbo->getResourceHandle());
}

bool GLShader::hasVertexAttribute(const std::string& attrName) const {
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : _builderPtrs) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    if (reflection.hasVertexAttr(attrName)) {
      return true;
    }
  }
  return false;
}

uint32_t GLShader::getVertexAttributeLocation(const std::string& attrName) const {
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : _builderPtrs) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    if (reflection.hasVertexAttr(attrName)) {
      return (uint32_t)reflection.getVertexAttrLocation(attrName);
    }
  }
  RUNTIME_EX_ASSERT(false,
                    "Attribute '" + attrName +
                        "' does not exist in shader. Cannot get attribute location.");
}

const ShaderReflection::BufferAttrInfo& GLShader::_getUniformBlockAttrInfo(
    const std::string& attrName) const {
  // @TODO(se) this method can be simplified when we pass the builder/set index in
  // for now we search all the builders for this Shader until we find the attr
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : _builderPtrs) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    auto const& ai = reflection.getUniformBufferAttr(attrName);
    if (ai.binding >= 0) {
      return ai;
    }
  }
  CHECK(false) << "Failed to find Uniform Block AttrInfo for '" << attrName << "'";
  static ShaderReflection::BufferAttrInfo avoid_warning;
  return avoid_warning;
}

void GLShader::_setUniformBlockAttribute(const ShaderReflection::BufferAttrInfo& ai,
                                         void* attrValueBytes,
                                         uint32_t attrSize,
                                         uint32_t vectorIndex) {
  // look up the UBO by binding
  const auto& it = _uniformBlocks.find(ai.binding);
  CHECK(it != _uniformBlocks.end());
  const auto& pubo = it->second;

  // validate the size
  // @TODO(se) Find out why the size sometimes doesn't match and then put this back!
  // CHECK(attrSize == (uint32_t)ai.size);

  // get offset for this parameter in this block
  uint32_t byte_offset = ai.offset;

  // adjust offset for array elements
  // stride has to be a multiple of 16
  // std140 can suck my balls
  uint32_t minimum_stride = (attrSize + 15) & ~0xF;
  byte_offset += (vectorIndex * minimum_stride);

  // validate offset
  CHECK(byte_offset + attrSize <= static_cast<uint32_t>(pubo->getNumBytes()));

  // write in the data
  pubo->updateSubData(attrValueBytes, attrSize, byte_offset, nullptr);
}

void GLShader::bindLocalUniformBlocks() {
  for (const auto& ub : _uniformBlocks) {
    // get the binding
    GLuint bufferBinding = ub.first;

    // get the UBO
    const auto& pubo = ub.second;

    // bind it
    glBindBufferBase(gl::GL_UNIFORM_BUFFER, bufferBinding, pubo->getResourceHandle());
  }
}

//
// specialization implementation of setUniformAttribute<float, 6>
//

template <>
void GLShader::setUniformAttribute<float, 6>(const std::string& attrName,
                                             const std::array<float, 6>& attrValue) {
  auto const& shader_mgr = getDeviceContext().getResourceManager().getShaderManager();
  for (auto const& builder : _builderPtrs) {
    auto const& reflection = shader_mgr.getReflection(*builder);
    auto const& ai = reflection.getUniformBufferAttr(attrName);
    if (ai.binding >= 0) {
      // unpack mat3x2 provided as float[6] to std140 layout
      std::array<float, 12> unpackedAttrValue = {attrValue[0],
                                                 attrValue[1],
                                                 0.0f,
                                                 0.0f,
                                                 attrValue[2],
                                                 attrValue[3],
                                                 0.0f,
                                                 0.0f,
                                                 attrValue[4],
                                                 attrValue[5],
                                                 0.0f,
                                                 0.0f};
      _setUniformBlockAttribute(ai, (void*)&unpackedAttrValue[0], sizeof(float) * 12);
      return;
    }
  }
  CHECK(false) << "Setting standalone uniform array '" << attrName << "'";
}

}  // namespace GL
}  // namespace GfxDriver
