#include "Builder.h"
#include "Library.h"

#include "../RenderError.h"

#include <regex>
#include <utility>

namespace GfxDriver {
namespace ShaderCompiler {

Builder::Builder(LibraryUqPtr library) {
  _libraryPtr = std::move(library);
}

Builder::~Builder() {
  _libraryPtr = nullptr;
}

void Builder::init(const std::string& typeDefinesMacro, const std::string& extensionStr) {
  _typeDefinesMacro = typeDefinesMacro;
  _extensionStr = extensionStr;
}

const std::string& Builder::getTemplate(const std::string& internalPath) const {
  CHECK(_libraryPtr);
  return _libraryPtr->get(internalPath);
}

std::string Builder::addExtensionAndPreprocessorInfo(const std::string& shaderSrc) {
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

}  // namespace ShaderCompiler
}  // namespace GfxDriver
