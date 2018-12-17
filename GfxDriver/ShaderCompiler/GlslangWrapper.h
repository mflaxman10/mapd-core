#ifndef GFXDRIVER_SHADER_COMPILER_GLSLANG_WRAPPER_H_
#define GFXDRIVER_SHADER_COMPILER_GLSLANG_WRAPPER_H_

#include <glslang/Public/ShaderLang.h>

#include "Types.h"

#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace GfxDriver {
namespace ShaderCompiler {

class GlslangIncluder : public glslang::TShader::Includer {
 public:
  explicit GlslangIncluder(const Library& library);
  virtual ~GlslangIncluder();

  // TODO(scb): any use for system vs local (currently both are treated the same)?
  IncludeResult* includeSystem(const char* headerName,
                               const char* includerName,
                               size_t inclusionDepth) override final;
  IncludeResult* includeLocal(const char* headerName,
                              const char* includerName,
                              size_t inclusionDepth) override final;

  void releaseInclude(IncludeResult*) override final;

  GlslangIncluder() = delete;

 private:
  using IncludeResultUqPtr = std::unique_ptr<IncludeResult>;
  using IncludeResultSet = std::set<IncludeResultUqPtr>;

  IncludeResultSet _resultSet;
  const Library& _library;
};

class GlslangWrapper {
 public:
  explicit GlslangWrapper(const Library& library);
  ~GlslangWrapper();

  // To validate the shader and skip spirv generation, pass nullptr for outSpirv
  bool glslToSpirv(const std::string& shaderSource,
                   const std::string& preamble,
                   EShLanguage eShaderStage,
                   Spirv* outSpirv,
                   bool automapLocations,
                   bool useSpvRules,
                   bool useVulkanRules,
                   bool dumpAST,
                   bool saveDisassembly);

  GlslangWrapper() = delete;
  GlslangWrapper(const GlslangWrapper&) = delete;
  GlslangWrapper& operator=(const GlslangWrapper&) = delete;

 private:
  const Library& _library;
  GlslangIncluder _includer;
  TBuiltInResource _resources;

  using TShaderUqPtr = std::unique_ptr<glslang::TShader>;
  using TProgramUqPtr = std::unique_ptr<glslang::TProgram>;

  void _setParseEnvironment(glslang::TShader* shader);
};

}  // namespace ShaderCompiler
}  // namespace GfxDriver

#endif  // GFXDRIVER_SHADER_COMPILER_GLSLANG_WRAPPER_H_