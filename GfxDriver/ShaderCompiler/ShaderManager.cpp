#include "ShaderManager.h"
#include "Library.h"
#ifdef HAVE_SPIRV
#include <glslang/Public/ShaderLang.h>
#include "GlslangWrapper.h"
#endif

#include "../RenderError.h"

#include <regex>
#include <utility>

namespace GfxDriver {
namespace ShaderCompiler {

#ifdef HAVE_SPIRV
static EShLanguage shaderStageToGlslEnum(ShaderStage eStage) {
  switch (eStage) {
    case ShaderStage::kVertex:
      return EShLangVertex;
    case ShaderStage::kFragment:
      return EShLangFragment;
    case ShaderStage::kGeometry:
      return EShLangGeometry;
  }
  THROW_RUNTIME_EX("Unknown shader stage");
  return EShLangVertex;
}
#endif

ShaderManager::ShaderManager(LibraryUqPtr library) : _library(std::move(library)) {
#ifdef HAVE_SPIRV
  _spvLevel = 0;
  _glslangWrapper = std::make_unique<GlslangWrapper>(*_library);
#endif
}

ShaderManager::~ShaderManager() {
#ifdef HAVE_SPIRV
  _glslangWrapper = nullptr;
#endif
  _library = nullptr;
}

void ShaderManager::init(const std::string& typeDefinesMacro,
                         const std::string& extensionStr) {
  _typeDefinesMacro = typeDefinesMacro;
  _extensionStr = extensionStr;
}

const std::string& ShaderManager::getTemplate(const std::string& internalPath) const {
  CHECK(_library);
#ifdef HAVE_SPIRV
  if (_spvLevel > 0) {
    std::string internalPathSpv = "Spirv/" + internalPath;
    return _library->get(internalPathSpv);
  } else {
    return _library->get(internalPath);
  }
#else
  return _library->get(internalPath);
#endif
}

std::string ShaderManager::addExtensionAndPreprocessorInfo(const std::string& shaderSrc) {
  std::regex versionRegex("#version\\s+\\d+\\s+core\\s*");
  std::smatch versionMatch;

  size_t idx = 0;
  if (std::regex_search(shaderSrc, versionMatch, versionRegex)) {
    idx = versionMatch.position() + versionMatch.length();
  }

  std::string rtn = shaderSrc;
  rtn.insert(idx, _extensionStr + "\n" + _typeDefinesMacro);
  return rtn;
}

#ifdef HAVE_SPIRV
bool ShaderManager::validateShader(const std::string& shaderSource,
                                   ShaderStage eShaderStage,
                                   bool automapLocations,
                                   bool useSpvRules,
                                   bool useVulkanRules,
                                   bool dumpAST) {
  std::string preamble(
      "#extension GL_KHX_shader_explicit_arithmetic_types : enable \n\n" +
      _typeDefinesMacro);
  return _glslangWrapper->glslToSpirv(shaderSource,
                                      preamble,
                                      shaderStageToGlslEnum(eShaderStage),
                                      nullptr,
                                      automapLocations,
                                      useSpvRules,
                                      useVulkanRules,
                                      dumpAST,
                                      false);
}

bool ShaderManager::generateSpirv(const std::string& shaderSource,
                                  ShaderStage eShaderStage,
                                  Spirv* outSpirv,
                                  bool automapLocations,
                                  bool useVulkanRules,
                                  bool saveDisassembly) {
  std::string preamble(
      "#extension GL_KHX_shader_explicit_arithmetic_types : enable \n\n" +
      _typeDefinesMacro);
  return _glslangWrapper->glslToSpirv(shaderSource,
                                      preamble,
                                      shaderStageToGlslEnum(eShaderStage),
                                      outSpirv,
                                      automapLocations,
                                      true,
                                      useVulkanRules,
                                      false,
                                      saveDisassembly);
}
#endif

}  // namespace ShaderCompiler
}  // namespace GfxDriver
