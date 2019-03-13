#ifndef GFXDRIVER_SHADER_COMPILER_SHADERMANAGER_H_
#define GFXDRIVER_SHADER_COMPILER_SHADERMANAGER_H_

#include "Types.h"

#include <string>

namespace GfxDriver {

enum class ShaderStage : uint8_t { kVertex, kFragment, kGeometry };

namespace ShaderCompiler {

// TODO(scb): shader cache to speed startup. This will require hashing the input
// shader and possibly even higher level inputs storing the hash with the compiled shader
// blob.

class ShaderManager {
 public:
  ShaderManager(LibraryUqPtr library);
  ~ShaderManager();

  //! Initialize the ShaderManager. Generally only called by the GfxDriver instance
  void init(const std::string& typeDefinesMacro, const std::string& extensionStr);

  //! Retrieve a raw template string from the shader library
  const std::string& getTemplate(const std::string& internal_path) const;

  //! Add GLSL extension information and type defines to a shader string
  std::string addExtensionAndPreprocessorInfo(const std::string& shaderSrc);

#ifdef HAVE_SPIRV
  bool validateShader(const std::string& shaderSource,
                      ShaderStage eShaderStage,
                      bool automapLocations,
                      bool useSpvRules,
                      bool useVulkanRules,
                      bool dumpAST);

  bool generateSpirv(const std::string& shaderSource,
                     ShaderStage eShaderStage,
                     Spirv* outSpirv,
                     bool automapLocations,
                     bool useVulkanRules,
                     bool saveDisassembly);

  // simple state counter to check if we need to pull SpirV compatible templates
  // or regular templates;
  void pushSpirv() { _spvLevel++; };
  void popSpirv() { _spvLevel--; };
#endif

  ShaderManager() = delete;
  ShaderManager(const ShaderManager&) = delete;
  ShaderManager& operator=(const ShaderManager&) = delete;

 private:
  LibraryUqPtr _library;
  std::string _typeDefinesMacro;
  std::string _extensionStr;

#ifdef HAVE_SPIRV
  GlslangWrapperUqPtr _glslangWrapper;
  int _spvLevel;
#endif
};

}  // namespace ShaderCompiler
}  // namespace GfxDriver
#endif  // GFXDRIVER_SHADER_COMPILER_SHADERMANAGER_H_
