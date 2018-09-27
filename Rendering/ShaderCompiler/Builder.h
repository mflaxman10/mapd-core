#ifndef RENDERING_SHADER_COMPILER_BUILDER_H_
#define RENDERING_SHADER_COMPILER_BUILDER_H_

#include "Types.h"

#include <string>

namespace Rendering {
namespace ShaderCompiler {

// TODO(scb): shader cache to speed startup. This will require hashing the input
// shader and possibly even higher level inputs storing the hash with the compiled shader
// blob.

class Builder {
 public:
  Builder(LibraryUqPtr library);
  ~Builder();

  //! Initialize the builder. Generally only called by the GfxDriver instance
  void init(const std::string& typeDefinesMacro, const std::string& extensionStr);

  //! Retrieve a raw template string from the shader library
  const std::string& getTemplate(const std::string& internal_path) const;

  //! Add GLSL extension information and type defines to a shader string
  std::string addExtensionAndPreprocessorInfo(const std::string& shaderSrc);

  Builder() = delete;
  Builder(const Builder&) = delete;
  Builder& operator=(const Builder&) = delete;

 private:
  LibraryUqPtr _libraryPtr;
  std::string _typeDefinesMacro;
  std::string _extensionStr;
};

}  // namespace ShaderCompiler
}  // namespace Rendering
#endif  // RENDERING_SHADER_COMPILER_BUILDER_H_
