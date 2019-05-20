#include "GLShader.h"
#include "GLShaderAttrInfo.h"
#include "GLShaderBlockLayout.h"

#include "../GLResourceManager.h"
#include "../MapDGL.h"
#include "../OpenGLContext.h"

#include "Utils.h"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/replace.hpp>

#define DEBUG_SUBROUTINE_BINDING 0

using namespace gl;

namespace GfxDriver {
namespace GL {

#if DEBUG_SUBROUTINE_BINDING
static std::map<GLenum, std::string> shader_stage_names = {{GL_VERTEX_SHADER, "Vert"},
                                                           {GL_GEOMETRY_SHADER, "Geom"},
                                                           {GL_FRAGMENT_SHADER, "Frag"}};
#endif

//
// GLSL string based shader compilation
//
GLShader::CompileResult GLShader::_compileShader(const GLuint shaderId,
                                                 const std::string& shaderSrc) {
  const GLchar* shaderSrcCode = shaderSrc.c_str();

  MAPD_CHECK_GL_ERROR(glShaderSource(shaderId, 1, &shaderSrcCode, nullptr));
  MAPD_CHECK_GL_ERROR(glCompileShader(shaderId));

  GLint compiled = 0;
  std::string error_string;

  MAPD_CHECK_GL_ERROR(glGetShaderiv(shaderId, GL_COMPILE_STATUS, &compiled));
  if (!compiled) {
    GLint log_length;
    MAPD_CHECK_GL_ERROR(glGetShaderiv(shaderId, GL_INFO_LOG_LENGTH, &log_length));
    if (log_length > 0) {
      error_string.resize(log_length);
      MAPD_CHECK_GL_ERROR(
          glGetShaderInfoLog(shaderId, log_length, nullptr, &error_string[0]));
    }
  }

  return {compiled, error_string};
}

std::string GLShader::_getShaderSource(const GLuint shaderId) const {
  if (!shaderId) {
    return std::string();
  }

  GLint source_length;
  MAPD_CHECK_GL_ERROR(glGetShaderiv(shaderId, GL_SHADER_SOURCE_LENGTH, &source_length));

  if (source_length > 0) {
    std::string source;
    source.resize(source_length);
    MAPD_CHECK_GL_ERROR(glGetShaderSource(shaderId, source_length, nullptr, &source[0]));
    return source;
  }

  return std::string();
}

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

void GLShader::_initResource(const std::string& vertSrc,
                             const std::string& fragSrc,
                             const std::string& geomSrc) {
  std::string vert_src = vertSrc;
  std::string frag_src = fragSrc;
  std::string geom_src = geomSrc;

  // final pre-processing
  // uniquify UBO suffices
  int uboSuffix = 0;
  while (boost::find_first(vert_src, "<uniqueUboSuffix>")) {
    boost::replace_first(vert_src, "<uniqueUboSuffix>", std::to_string(uboSuffix++));
  }
  while (boost::find_first(frag_src, "<uniqueUboSuffix>")) {
    boost::replace_first(frag_src, "<uniqueUboSuffix>", std::to_string(uboSuffix++));
  }
  while (boost::find_first(geom_src, "<uniqueUboSuffix>")) {
    boost::replace_first(geom_src, "<uniqueUboSuffix>", std::to_string(uboSuffix++));
  }

  // Vertex shader
  {
    MAPD_CHECK_GL_ERROR((_vertShaderId = glCreateShader(GL_VERTEX_SHADER)));

    auto compile_result = _compileShader(_vertShaderId, vert_src);

    if (!compile_result.first) {
      _cleanupResource();
#ifdef NDEBUG
      THROW_RUNTIME_EX("Error compiling vertex shader: " + compile_result.second + "\n");
#else
      THROW_RUNTIME_EX("Error compiling vertex shader: " + compile_result.second +
                       "\n\nVertex shader src:\n\n" + vert_src);
#endif
    }
  }

  // Geometry shader
  {
    if (geomSrc.length()) {
      MAPD_CHECK_GL_ERROR((_geomShaderId = glCreateShader(GL_GEOMETRY_SHADER)));

      auto compile_result = _compileShader(_geomShaderId, geom_src);

      if (!compile_result.first) {
        _cleanupResource();
#ifdef NDEBUG
        THROW_RUNTIME_EX("Error compiling geometry shader: " + compile_result.second +
                         "\n");
#else
        THROW_RUNTIME_EX("Error compiling geometry shader: " + compile_result.second +
                         "\n\nGeometry shader src:\n\n" + geom_src);
#endif
      }
    }
  }

  // Fragment shader
  {
    MAPD_CHECK_GL_ERROR((_fragShaderId = glCreateShader(GL_FRAGMENT_SHADER)));

    auto compile_result = _compileShader(_fragShaderId, frag_src);

    if (!compile_result.first) {
      _cleanupResource();
#ifdef NDEBUG
      THROW_RUNTIME_EX("Error compiling fragment shader: " + compile_result.second +
                       "\n");
#else
      THROW_RUNTIME_EX("Error compiling fragment shader: " + compile_result.second +
                       "\n\nFragment shader src:\n\n" + frag_src);
#endif
    }
  }

  // Program
  {
    MAPD_CHECK_GL_ERROR((_programId = glCreateProgram()));
    RUNTIME_EX_ASSERT(_programId != 0,
                      "An error occurred trying to create a shader program");

    MAPD_CHECK_GL_ERROR(glAttachShader(_programId, _vertShaderId));
    if (_geomShaderId) {
      MAPD_CHECK_GL_ERROR(glAttachShader(_programId, _geomShaderId));
    }

    MAPD_CHECK_GL_ERROR(glAttachShader(_programId, _fragShaderId));
    auto link_result = _linkProgram(_programId);
    if (!link_result.first) {
      // clean out the shader references
      _cleanupResource();
#ifdef NDEBUG
      THROW_RUNTIME_EX("Error linking shader: " + link_result.second + "\n");
#else
      THROW_RUNTIME_EX(
          "Error linking the shader: " + link_result.second + "\n\nVertex Shader Src:\n" +
          vert_src + "\n\nFragment shader src:\n" + frag_src +
          (geom_src.length() ? "\n\nGeometry Shader Src:\n" + geom_src : ""));
#endif
    }
  }

  auto myRsrc = getSharedResourceFromTypePtr(this);
  CHECK(myRsrc && myRsrc.get() == this);

  _setupUniformBlocksAndAttrs(myRsrc);
  _setupShaderStorageBlocksAndAttrs(myRsrc);
  _setupVertexAttrs();

  // TODO: scb (formalize stages present in shader (program) module)
  std::vector<GLenum> supportedStages = {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER};
  if (geomSrc.size() > 0) {
    supportedStages.push_back(GL_GEOMETRY_SHADER);
  }
  _setupSubroutines(supportedStages);

  _setUsable();
}

//
// SPIRV binary based shader compilation
//
GLShader::CompileResult GLShader::_compileShader(const gl::GLuint shaderId,
                                                 const spirv_t& spirv,
                                                 const std::string& entryPoint) {
  CHECK(spirv.size() > 0);

  GLint compiled;
  std::string error_string;
  MAPD_CHECK_GL_ERROR(glCompileShader(shaderId));

  MAPD_CHECK_GL_ERROR(glShaderBinary(1,
                                     &shaderId,
                                     GL_SHADER_BINARY_FORMAT_SPIR_V,
                                     (void*)spirv.data(),
                                     static_cast<GLsizei>(spirv.size() * 4)));
  MAPD_CHECK_GL_ERROR(glSpecializeShaderARB(
      shaderId, entryPoint.empty() ? "main" : entryPoint.c_str(), 0, nullptr, nullptr));

  MAPD_CHECK_GL_ERROR(glGetShaderiv(shaderId, GL_COMPILE_STATUS, &compiled));
  if (!compiled) {
    GLint log_length;
    MAPD_CHECK_GL_ERROR(glGetShaderiv(shaderId, GL_INFO_LOG_LENGTH, &log_length));
    if (log_length > 0) {
      error_string.resize(log_length);
      MAPD_CHECK_GL_ERROR(
          glGetShaderInfoLog(shaderId, log_length, nullptr, &error_string[0]));
    }
  }

  return {compiled, error_string};
}

void GLShader::_initResource(const std::array<spirv_t, 3>& spirv,
                             const std::array<std::string, 3>& entryPoints) {
  std::string errStr;

  // vertex shader (required)
  {
    MAPD_CHECK_GL_ERROR((_vertShaderId = glCreateShader(GL_VERTEX_SHADER)));
    auto compile_result = _compileShader(_vertShaderId, spirv[0], entryPoints[0]);
    if (!compile_result.first) {
      _cleanupResource();
      THROW_RUNTIME_EX("Error specializing vertex shader: " + compile_result.second);
    }
  }

  // fragment shader (required)
  {
    MAPD_CHECK_GL_ERROR((_fragShaderId = glCreateShader(GL_FRAGMENT_SHADER)));
    auto compile_result = _compileShader(_fragShaderId, spirv[1], entryPoints[1]);
    if (!compile_result.first) {
      _cleanupResource();
      THROW_RUNTIME_EX("Error specializing fragment shader: " + compile_result.second);
    }
  }

  // geometry shader (optional)
  {
    if (!spirv[2].empty()) {
      MAPD_CHECK_GL_ERROR((_geomShaderId = glCreateShader(GL_GEOMETRY_SHADER)));
      auto compile_result = _compileShader(_geomShaderId, spirv[2], entryPoints[2]);
      if (!compile_result.first) {
        _cleanupResource();
        THROW_RUNTIME_EX("Error specializing geometry shader: " + compile_result.second);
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
    if (!spirv[2].empty()) {
      MAPD_CHECK_GL_ERROR(glAttachShader(_programId, _geomShaderId));
    }

    auto link_result = _linkProgram(_programId);
    if (!link_result.first) {
      // clean out the shader references
      _cleanupResource();
      THROW_RUNTIME_EX("Error linking Spirv based shader: " + link_result.second);
    }
  }

  auto myRsrc = getSharedResourceFromTypePtr(this);
  CHECK(myRsrc && myRsrc.get() == this);

  _setupUniformBlocksAndAttrs(myRsrc);
  _setupShaderStorageBlocksAndAttrs(myRsrc);
  _setupVertexAttrs();

  _setUsable();
}

void GLShader::_initResource(ShaderManager::BuilderShPtrVector& builders) {
  _builderPtrs = builders;
  auto const& shader_mgr = getOpenGLContext(this).getResourceManager().getShaderManager();

  if (shader_mgr.isSpirvEnabled()) {
    // TODO(scb): this is an unnecessary copy of the spirv, which is stored in
    // the builder cache. The safest solution is to simply wrap the Builder's spirv cache
    // with a shared_ptr and return that instead.
    std::array<spirv_t, 3> spirv;
    std::array<std::string, 3> entryPoints;
    for (size_t i = 0; i < _builderPtrs.size(); ++i) {
      if (_builderPtrs[i] != nullptr) {
        spirv[i] = shader_mgr.buildSpirv(*_builderPtrs[i]);
        entryPoints[i] = _builderPtrs[i]->getEntryPoint();
      }
    }
    _initResource(spirv, entryPoints);
  } else {
    // TODO(scb): this is an unnecessary copy of the GLSL. See above.
    std::array<std::string, 3> shader_src;
    for (size_t i = 0; i < _builderPtrs.size(); ++i) {
      if (_builderPtrs[i] != nullptr) {
        shader_src[i] = shader_mgr.buildGlsl(*_builderPtrs[i]);
      }
    }
    _initResource(shader_src[0], shader_src[1], shader_src[2]);
    auto subroutineMap = shader_mgr.mergeSubroutineMaps(_builderPtrs);
    setSubroutines(subroutineMap);
  }
}

void GLShader::_clone(GLShader& dest) {
  CHECK_GT(_builderPtrs.size(), 0);
  DeviceContext::ContextGuard ctx_guard(&dest.getDeviceContext(), true);
  dest._initResource(_builderPtrs);

  if (!getOpenGLContext(this).getResourceManager().getShaderManager().isSpirvEnabled()) {
    // Copy subroutine attr map
    dest._uniformSubroutineAttrs.clear();
    for (const auto& itr : _uniformSubroutineAttrs) {
      const auto& attr = *itr.second;
      dest._uniformSubroutineAttrs.emplace(
          attr.subroutineName,
          std::make_unique<UniformSubroutineAttrInfo>(attr.subroutineName,
                                                      attr.size,
                                                      attr.location,
                                                      attr.index,
                                                      attr.shaderStage,
                                                      attr.compatibleSubroutines));
    }
  }
}

void GLShader::_setupVertexAttrs() {
  GLint numAttrs;
  GLchar attrName[512];
  GLint attrType;
  GLint attrSz;
  GLuint attrLoc;

  _vertexAttrs.clear();
  MAPD_CHECK_GL_ERROR(glGetProgramiv(_programId, GL_ACTIVE_ATTRIBUTES, &numAttrs));
  for (int i = 0; i < numAttrs; ++i) {
    MAPD_CHECK_GL_ERROR(glGetActiveAttrib(
        _programId, i, 512, nullptr, &attrSz, (GLenum*)&attrType, attrName));
    MAPD_CHECK_GL_ERROR((attrLoc = glGetAttribLocation(_programId, attrName)));

    _vertexAttrs.insert(std::make_pair(
        std::string(attrName),
        std::make_unique<AttrInfo>(static_cast<GLenum>(attrType), attrSz, attrLoc)));
  }
}

void GLShader::_setupSubroutines(const std::vector<GLenum>& supportedStages) {
  GLchar attrName[512];
  GLint attrSz;
  GLuint attrLoc;
  GLint numSubroutines;
  GLint numCompatibleSubroutines;

  std::unordered_map<GLenum, std::vector<GLuint>>::iterator itr;
  for (const auto stage : supportedStages) {
    MAPD_CHECK_GL_ERROR(glGetProgramStageiv(
        _programId, stage, GL_ACTIVE_SUBROUTINE_UNIFORMS, &numSubroutines));

    if (numSubroutines > 0) {
      itr =
          _activeSubroutines
              .emplace(std::make_pair(GLenum(stage), std::vector<GLuint>(numSubroutines)))
              .first;
    }

    for (int i = 0; i < numSubroutines; ++i) {
      MAPD_CHECK_GL_ERROR(glGetActiveSubroutineUniformiv(_programId,
                                                         stage,
                                                         i,
                                                         GL_NUM_COMPATIBLE_SUBROUTINES,
                                                         &numCompatibleSubroutines));
      MAPD_CHECK_GL_ERROR(
          glGetActiveSubroutineUniformiv(_programId, stage, i, GL_UNIFORM_SIZE, &attrSz));

      MAPD_CHECK_GL_ERROR(
          glGetActiveSubroutineUniformName(_programId, stage, i, 512, nullptr, attrName));
      std::string attrNameStr(attrName);

      attrLoc = MAPD_CHECK_GL_ERROR(
          glGetSubroutineUniformLocation(_programId, stage, attrName));

      std::vector<GLint> compatibleSubroutinesIdxs(numCompatibleSubroutines);
      std::unordered_map<std::string, GLuint> compatibleSubroutines;

      RUNTIME_EX_ASSERT(numCompatibleSubroutines > 0,
                        "Invalid subroutine attribute \"" + attrNameStr +
                            "\". It does not have any compatible subroutines.");

      MAPD_CHECK_GL_ERROR(glGetActiveSubroutineUniformiv(_programId,
                                                         stage,
                                                         i,
                                                         GL_COMPATIBLE_SUBROUTINES,
                                                         &compatibleSubroutinesIdxs[0]));

      for (int j = 0; j < numCompatibleSubroutines; ++j) {
        MAPD_CHECK_GL_ERROR(glGetActiveSubroutineName(
            _programId, stage, compatibleSubroutinesIdxs[j], 512, nullptr, attrName));
        std::string subroutineName(attrName);
        compatibleSubroutines.emplace(subroutineName, compatibleSubroutinesIdxs[j]);
        if (j == 0) {
          itr->second[attrLoc] = compatibleSubroutinesIdxs[j];
        }
      }

      _uniformSubroutineAttrs.emplace(
          attrNameStr,
          std::make_unique<UniformSubroutineAttrInfo>(
              attrNameStr, attrSz, attrLoc, i, stage, compatibleSubroutines));
    }
  }
}

void GLShader::_setupUniformBlocksAndAttrs(GLShaderShPtr& myRsrcPtr) {
  GLint numAttrs;
  GLchar attrName[512];
  GLint attrType;
  GLint attrSz;
  GLuint attrLoc;

  // setup the uniform blocks
  _uniformBlockAttrs.clear();
  MAPD_CHECK_GL_ERROR(glGetProgramiv(_programId, GL_ACTIVE_UNIFORM_BLOCKS, &numAttrs));
  std::set<GLuint> uniformBlockAttrIndices;

  for (GLint i = 0; i < numAttrs; ++i) {
    MAPD_CHECK_GL_ERROR(
        glGetActiveUniformBlockName(_programId, i, 512, nullptr, attrName));
    std::string attrBlockName(attrName);

    GLint bufSz;
    MAPD_CHECK_GL_ERROR(
        glGetActiveUniformBlockiv(_programId, i, GL_UNIFORM_BLOCK_DATA_SIZE, &bufSz));

    GLint activeBlockUniforms;
    MAPD_CHECK_GL_ERROR(glGetActiveUniformBlockiv(
        _programId, i, GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS, &activeBlockUniforms));

    std::vector<GLint> activeBlockUniformIndices(activeBlockUniforms);
    MAPD_CHECK_GL_ERROR(glGetActiveUniformBlockiv(_programId,
                                                  i,
                                                  GL_UNIFORM_BLOCK_ACTIVE_UNIFORM_INDICES,
                                                  &activeBlockUniformIndices[0]));

    // we don't care what the binding indices are, as long as they're unique
    // so set the binding index manually to be the same as the block index
    GLint bindingIndex = i;
    MAPD_CHECK_GL_ERROR(glUniformBlockBinding(_programId, i, bindingIndex));

    // TODO(croot): support different layouts for shader blocks. I don't think there's
    // a way to query this using the program introspection API, so we'll need to parse the
    // shader's source code. Right now, hard-coding STD140 for QueryRenderer

    // TODO(croot): I think we'll need to add the order the attributes are added to the
    // shader block layout by parsing the block as well, so we'll need to manually parse
    // the block code
    auto blockItr = _uniformBlockAttrs.insert(
        make_pair(attrBlockName,
                  std::make_unique<UniformBlockAttrInfo>(myRsrcPtr,
                                                         attrBlockName,
                                                         i,
                                                         bufSz,
                                                         bindingIndex,
                                                         ShaderBlockLayoutType::STD140)));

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

      GLint blockIndex = -1;
      MAPD_CHECK_GL_ERROR(
          glGetActiveUniformsiv(_programId, 1, &i, GL_UNIFORM_BLOCK_INDEX, &blockIndex));

      // simon.eves 12/14/18
      // this is fugly AF, but I refuse to add any more data structures
      // and *absolutely* refuse to add a Boost::multi_index, so instead
      // of the previous find() in _uniformBlockAttrs by name, we loop
      // to find the element which has this block index
      auto blockItr = _uniformBlockAttrs.begin();
      while (blockItr != _uniformBlockAttrs.end() &&
             blockItr->second->blockIndex != blockIndex) {
        blockItr++;
      }
      RUNTIME_EX_ASSERT(blockItr != _uniformBlockAttrs.end(),
                        "Could not find uniform block with block index " +
                            std::to_string(blockIndex) + " (" + attrFullNameStr + ")");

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
    } else {
      attrLoc =
          MAPD_CHECK_GL_ERROR(glGetUniformLocation(_programId, attrFullNameStr.c_str()));

      _uniformAttrs.insert(make_pair(
          attrFullNameStr,
          createUniformAttrInfoPtr(static_cast<GLenum>(attrType), attrSz, attrLoc)));
    }
  }

  // verify that the uniform block was build properly
  for (const auto& uniformBlockItr : _uniformBlockAttrs) {
    uniformBlockItr.second->blockLayoutPtr->endAddingAttrs();
    CHECK(static_cast<size_t>(uniformBlockItr.second->bufferSize) ==
          uniformBlockItr.second->blockLayoutPtr->getNumBytesInBlock())
        << uniformBlockItr.second->blockName << ": " << uniformBlockItr.second->bufferSize
        << " != " << uniformBlockItr.second->blockLayoutPtr->getNumBytesInBlock();
  }

  // create the uniform blocks for the shader's own parameters
  for (const auto& uba : _uniformBlockAttrs) {
    // get the info
    const auto& info = uba.second;
    uint64_t bufferSize = static_cast<uint64_t>(info->bufferSize);
    GLint blockIndex = info->blockIndex;
    GLint bindingIndex = info->bufferBindingIndex;

    // round up the required size to the UBO alignment for the device
    // otherwise the UBO creation will throw a warning
    uint64_t uboAlignment = GLShaderBlockLayout::getUniformBufferAlignmentBytes();
    uint64_t actualBufferSize =
        ((bufferSize + uboAlignment - 1) / uboAlignment) * uboAlignment;

    // create the UBO and add its ShPtr and binding index to the map
    _uniformBlocks[blockIndex] =
        std::make_pair(bindingIndex,
                       getOpenGLContext(this).getResourceManager().createUniformBuffer(
                           actualBufferSize));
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
    GLint bindingIndex = values[0];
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
    auto blockItr = _shaderStorageBlockAttrs.insert(make_pair(
        attrBlockName,
        std::make_unique<ShaderStorageBlockAttrInfo>(myRsrcPtr,
                                                     attrBlockName,
                                                     i,
                                                     bufferSize,
                                                     bindingIndex,
                                                     ShaderBlockLayoutType::STD430)));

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
  _vertexAttrs.clear();
  _vertShaderId = 0;
  _geomShaderId = 0;
  _fragShaderId = 0;
  _programId = 0;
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

UniformBlockAttrInfo* GLShader::_validateUniformBlockAttr(const std::string& blockName,
                                                          const GLUniformBufferShPtr& ubo,
                                                          const int idx) {
  validateUsability(__FILE__, __LINE__);

  auto itr = _uniformBlockAttrs.find(blockName);

  // TODO(croot): check if bound
  RUNTIME_EX_ASSERT(itr != _uniformBlockAttrs.end(),
                    "Uniform block \"" + blockName + "\" is not defined in the shader.");

  RUNTIME_EX_ASSERT(
      ubo != nullptr,
      "Uniform buffer object is null. Cannot bind it to the block " + blockName + ".");

  DeviceContext* deviceCtx = DeviceContext::getCurrentThreadDevice();

  // this should've already passed via the validateUsability() method above.
  CHECK(deviceCtx);
  OpenGLContext* glContext = dynamic_cast<OpenGLContext*>(deviceCtx);
  RUNTIME_EX_ASSERT(glContext->getBoundUniformBuffer() == ubo,
                    "The uniform buffer object is not currently bound to the active "
                    "renderer. Bind the UBO first.");

  RUNTIME_EX_ASSERT(idx < (int)ubo->numItems(),
                    "Index " + std::to_string(idx) + " out of bounds. Ubo has only " +
                        std::to_string(ubo->numItems()) + " blocks.");

  return itr->second.get();
}

ShaderStorageBlockAttrInfo* GLShader::_validateShaderStorageBlockAttr(
    const std::string& blockName,
    const GLShaderStorageBufferShPtr& ssbo,
    const int idx) {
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

  RUNTIME_EX_ASSERT(idx < (int)ssbo->numItems(),
                    "Index " + std::to_string(idx) + " out of bounds. SSBO has only " +
                        std::to_string(ssbo->numItems()) + " blocks.");

  return itr->second.get();
}

UniformSubroutineAttrInfo* GLShader::_validateSubroutineAttr(
    const std::string& attrName) {
  validateUsability(__FILE__, __LINE__);

  auto itr = _uniformSubroutineAttrs.find(attrName);

  // TODO(croot): check if bound
  RUNTIME_EX_ASSERT(
      itr != _uniformSubroutineAttrs.end(),
      "Uniform subroutine \"" + attrName +
          "\" is not defined in the shader, or does not have compatible subroutines.");

  return itr->second.get();
}

bool GLShader::hasUniformAttribute(const std::string& attrName) {
  // look for a matching UBO attr first
  for (const auto& uba : _uniformBlockAttrs) {
    if (uba.second->activeAttrs.find(attrName) != uba.second->activeAttrs.end()) {
      return true;
    }
  }
  // then the regular uniforms
  UniformAttrMap::const_iterator iter = _uniformAttrs.find(attrName);
  return (iter != _uniformAttrs.end());
}

bool GLShader::hasSubroutine(const std::string& attrName) {
  return (_uniformSubroutineAttrs.find(attrName) != _uniformSubroutineAttrs.end());
}

GLenum GLShader::getUniformAttributeGLType(const std::string& attrName) {
  // look for a matching UBO attr first
  for (const auto& uba : _uniformBlockAttrs) {
    const auto& itr = uba.second->activeAttrs.find(attrName);
    if (itr != uba.second->activeAttrs.end()) {
      return itr->second->type;
    }
  }
  // then the regular uniforms
  UniformAttrMap::const_iterator iter = _uniformAttrs.find(attrName);
  RUNTIME_EX_ASSERT(iter != _uniformAttrs.end(),
                    "GLShader::getUniformAttributeGLType(): uniform attribute \"" +
                        attrName + "\" does not exist in shader.");
  return iter->second->type;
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
                                          const GLenum startTexImageUnit) {
  UniformSamplerAttr* samplerAttr = _validateSamplerAttr(attrName);

  RUNTIME_EX_ASSERT(
      samplerAttr->size == 1,
      "The sampler attribute \"" + attrName + "\" is an array of size " +
          std::to_string(samplerAttr->size) +
          " and its image unit must be set using setSamplerArrayTextureImageUnit()");

  samplerAttr->setTexImgUnit(startTexImageUnit);
}

GLenum GLShader::setSamplerArrayTextureImageUnit(const std::string& attrName,
                                                 const GLenum startTexImageUnit,
                                                 const int numElemsToSet) {
  UniformSamplerAttr* samplerAttr = _validateSamplerAttr(attrName);
  return samplerAttr->setTexImgUnit(startTexImageUnit, numElemsToSet);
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
                                          const int startImgUnit) {
  UniformImageLoadStoreAttr* imgAttr = _validateImageLoadStoreAttr(attrName);
  imgAttr->setImgUnit(startImgUnit, imgAttr->size);
}

void GLShader::setSubroutine(const std::string& subroutineAttrName,
                             const std::string& compatibleSubroutineName) {
  auto boundShader = getOpenGLContext(this).getBoundShader();
  RUNTIME_EX_ASSERT(boundShader != nullptr && boundShader.get() == this,
                    "Cannot set subroutine uniforms for shader. The shader must be bound "
                    "to the glcontext first.");

  UniformSubroutineAttrInfo* subAttr = _validateSubroutineAttr(subroutineAttrName);
  RUNTIME_EX_ASSERT(subAttr->size == 1,
                    "Subroutine array sizes do not match. Cannot set an array of  "
                    "subroutine attributes. The \"" +
                        subroutineAttrName + "\" shader attribute is size " +
                        std::to_string(subAttr->size) +
                        " and trying to set a subroutine for only 1.");

  auto shaderStage = subAttr->shaderStage;
  auto attrLoc = subAttr->location;
  auto subIdx = subAttr->getCompatibleSubroutineIndex(compatibleSubroutineName);

  auto itr = _activeSubroutines.find(shaderStage);
  CHECK(itr != _activeSubroutines.end() && itr->second.size() > attrLoc);
  itr->second[attrLoc] = subIdx;

  // TODO(croot): As indicated here:
  // https://www.opengl.org/wiki/Shader_Subroutine#Runtime_selection
  // The subroutine selection is not actually part of the program but a
  // context state attribute -- given that, should we move this to
  // GLBindState somewhere? That's not as logical given the
  // "shader" object here, but it would ensure things are in
  // sync in that way, particularly if there's ever a case where
  // the state is saved/restored.

  MAPD_CHECK_GL_ERROR(
      glUniformSubroutinesuiv(shaderStage, itr->second.size(), &(itr->second[0])));
}

void GLShader::setSubroutines(const SubroutineMap& subroutineValsRaw) {
  // First resolve required vs optional subroutines.
  std::unordered_map<std::string, std::string> subroutineVals;
  for (const auto& s : subroutineValsRaw) {
    if (hasSubroutine(s.first)) {  // check if we have the subroutine uniform
      subroutineVals[s.first] = s.second.first;  // copy to the final map
    } else {
      // couldn't find subroutine uniform, error if it was required
      RUNTIME_EX_ASSERT(!s.second.second,
                        "Unable to locate required subroutine uniform " + s.first + ".");
    }
  }

  UniformSubroutineAttrInfo* subAttr;

  size_t cnt = 0;
  for (auto itr : _activeSubroutines) {
    cnt += itr.second.size();
  }

#if DEBUG_SUBROUTINE_BINDING
  if (subroutineVals.size() != cnt) {
    std::cerr << "bindings set (" << std::to_string(subroutineVals.size())
              << "):" << std::endl;
    for (const auto& s : subroutineVals) {
      std::cerr << "[" << s.first << "] = " << s.second << std::endl;
    }
  }
#endif

  RUNTIME_EX_ASSERT(subroutineVals.size() == cnt,
                    "setSubroutines() requires all subroutine uniform attributes to be "
                    "set for the entire shader program. The user supplied " +
                        std::to_string(subroutineVals.size()) +
                        " subroutines to set but there are " + std::to_string(cnt) +
                        " uniform subroutines to set in the shader.");

#if DEBUG_SUBROUTINE_BINDING
  std::cout << "Building subroutine index binding table:" << std::endl;
#endif
  for (auto itr : subroutineVals) {
    subAttr = _validateSubroutineAttr(itr.first);

    RUNTIME_EX_ASSERT(subAttr->size == 1,
                      "Subroutine array sizes do not match. Cannot set an array of  "
                      "subroutine attributes. The \"" +
                          itr.first + "\" shader attribute is size " +
                          std::to_string(subAttr->size) +
                          " and trying to set a subroutine for only 1.");

    auto shaderStage = subAttr->shaderStage;
    auto attrLoc = subAttr->location;
    auto subIdx = subAttr->getCompatibleSubroutineIndex(itr.second);

#if DEBUG_SUBROUTINE_BINDING
    std::cout << "  resolving \"" << subAttr->subroutineName << "\"";
    std::cout << " location: " << std::to_string(attrLoc) << std::endl;
    std::cout << "  \"" << itr.second << "\"=" << subIdx << std::endl;
#endif

    auto subitr = _activeSubroutines.find(shaderStage);
    CHECK(subitr != _activeSubroutines.end() && subitr->second.size() > attrLoc);
    subitr->second[attrLoc] = subIdx;
  }

#if DEBUG_SUBROUTINE_BINDING
  std::cout << "Subroutine tables [gpu:" << _deviceCtx.getGpuId()
            << " shader:" << getResourceHandle() << "]:" << std::endl;
  for (auto itr : _activeSubroutines) {
    std::cout << "  [" << shader_stage_names[itr.first] << "]: ";
    for (auto i : itr.second) {
      std::cout << i << ",";
    }
    std::cout << std::endl;
  }
#endif
}

void GLShader::bindSubroutines() {
  auto boundShader = getOpenGLContext(this).getBoundShader();
  RUNTIME_EX_ASSERT(boundShader != nullptr && boundShader.get() == this,
                    "Cannot set subroutine uniforms for shader. The shader must be bound "
                    "to the glContext first.");

  for (auto itr : _activeSubroutines) {
    MAPD_CHECK_GL_ERROR(
        glUniformSubroutinesuiv(itr.first, itr.second.size(), &(itr.second[0])));
  }
}

bool GLShader::hasUniformBlock(const std::string& blockName) const {
  return _uniformBlockAttrs.find(blockName) != _uniformBlockAttrs.end();
}

bool GLShader::hasUniformBlockAttribute(const std::string& attrName) const {
  for (auto& itr : _uniformBlockAttrs) {
    if (itr.second->activeAttrs.find(attrName) != itr.second->activeAttrs.end()) {
      return true;
    }
  }

  return false;
}
GLShaderBlockLayoutShPtr GLShader::getUniformBlockLayout(
    const std::string& blockName) const {
  const auto itr = _uniformBlockAttrs.find(blockName);

  RUNTIME_EX_ASSERT(itr != _uniformBlockAttrs.end(),
                    "Uniform block \"" + blockName + "\" does not exist in shader.");

  return itr->second->blockLayoutPtr;
}

void GLShader::bindUniformBufferToBlock(const std::string& blockName,
                                        const GLUniformBufferShPtr& ubo,
                                        const int idx,
                                        const GLShaderBlockLayoutShPtr& layoutPtr) {
  UniformBlockAttrInfo* blockAttr = _validateUniformBlockAttr(blockName, ubo, idx);
  if (idx < 0) {
    blockAttr->bindBuffer(ubo->getResourceHandle());
  } else {
    size_t numBytes = ubo->getNumBytesPerItem(layoutPtr);
    size_t offset = (layoutPtr ? ubo->getBufferLayoutData(layoutPtr).second : 0);
    blockAttr->bindBuffer(ubo->getResourceHandle(), offset + idx * numBytes, numBytes);
  }
}

bool GLShader::hasShaderStorageBlock(const std::string& blockName) const {
  return _shaderStorageBlockAttrs.find(blockName) != _shaderStorageBlockAttrs.end();
}

bool GLShader::hasShaderStorageBlockAttribute(const std::string& attrName) const {
  for (auto& itr : _shaderStorageBlockAttrs) {
    if (itr.second->activeAttrs.find(attrName) != itr.second->activeAttrs.end()) {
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
                                              const GLShaderStorageBufferShPtr& ssbo,
                                              const int idx,
                                              const GLShaderBlockLayoutShPtr& layoutPtr) {
  ShaderStorageBlockAttrInfo* blockAttr =
      _validateShaderStorageBlockAttr(blockName, ssbo, idx);
  if (idx < 0) {
    blockAttr->bindBuffer(ssbo->getResourceHandle());
  } else {
    size_t numBytes = ssbo->getNumBytesPerItem(layoutPtr);
    size_t offset = (layoutPtr ? ssbo->getBufferLayoutData(layoutPtr).second : 0);
    blockAttr->bindBuffer(ssbo->getResourceHandle(), offset + idx * numBytes, numBytes);
  }
}

bool GLShader::hasVertexAttribute(const std::string& attrName) const {
  auto iter = _vertexAttrs.find(attrName);
  return (iter != _vertexAttrs.end());
}

GLuint GLShader::getVertexAttributeLocation(const std::string& attrName) const {
  AttrMap::const_iterator iter = _vertexAttrs.find(attrName);

  RUNTIME_EX_ASSERT(iter != _vertexAttrs.end(),
                    "Attribute \"" + attrName +
                        "\" does not exist in shader. Cannot get attribute location.");

  AttrInfo* info = iter->second.get();

  return info->location;
}

void GLShader::_setUniformBlockAttribute(const UniformBlockAttrInfo& info,
                                         const std::string& attrName,
                                         void* attrValueBytes,
                                         uint32_t attrSize,
                                         uint32_t vectorIndex) {
  // get offset for this parameter in this block
  uint32_t byte_offset = info.blockLayoutPtr->getAttributeByteOffset(attrName);

  // adjust offset for array elements
  // stride has to be a multiple of 16
  // std140 can suck my balls
  uint32_t minimum_stride = (attrSize + 15) & ~0xF;
  byte_offset += (vectorIndex * minimum_stride);

  // validate offset
  CHECK(byte_offset + attrSize <= static_cast<uint32_t>(info.bufferSize));

  // get the UBO by block index
  const auto& it = _uniformBlocks.find(info.blockIndex);
  CHECK(it != _uniformBlocks.end());

  // write in the data
  const auto& pubo = it->second.second;
  pubo->updateSubData(attrValueBytes, attrSize, byte_offset, nullptr);
}

void GLShader::bindLocalUniformBlocks() {
  for (const auto& ub : _uniformBlocks) {
    // get the binding index
    GLuint bindingIndex = ub.second.first;

    // get the UBO
    const auto& pubo = ub.second.second;

    // bind it
    glBindBufferBase(gl::GL_UNIFORM_BUFFER, bindingIndex, pubo->getResourceHandle());
  }
}

//
// specialization implementation of setUniformAttribute<float, 6>
//

template <>
void GLShader::setUniformAttribute<float, 6>(const std::string& attrName,
                                             const std::array<float, 6>& attrValue) {
  for (const auto& uba : _uniformBlockAttrs) {
    if (uba.second->activeAttrs.find(attrName) != uba.second->activeAttrs.end()) {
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
      _setUniformBlockAttribute(
          *uba.second, attrName, (void*)&unpackedAttrValue[0], sizeof(float) * 12);
      return;
    }
  }
  CHECK(false) << "Setting standalone uniform array '" << attrName << "'";
}

}  // namespace GL
}  // namespace GfxDriver
