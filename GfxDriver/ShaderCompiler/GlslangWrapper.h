#ifndef GFXDRIVER_SHADER_COMPILER_GLSLANG_WRAPPER_H_
#define GFXDRIVER_SHADER_COMPILER_GLSLANG_WRAPPER_H_

#include <glslang/Public/ShaderLang.h>

#include "GfxDriver/ShaderCompiler/Types.h"
#include "GfxDriver/Types.h"

#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace gfx {

class GlslangIncluder : public glslang::TShader::Includer {
 public:
  explicit GlslangIncluder(const Library& library);
  ~GlslangIncluder() override;

  // TODO(scb): any use for system vs local (currently both are treated the same)?
  IncludeResult* includeSystem(const char* headerName,
                               const char* includerName,
                               size_t inclusionDepth) final;
  IncludeResult* includeLocal(const char* headerName,
                              const char* includerName,
                              size_t inclusionDepth) final;

  void releaseInclude(IncludeResult*) final;

  GlslangIncluder() = delete;

 private:
  using IncludeResultUqPtr = std::unique_ptr<IncludeResult>;
  using IncludeResultSet = std::set<IncludeResultUqPtr>;

  IncludeResultSet _resultSet;
  const Library& _library;
};

class GlslangWrapper {
 public:
  using CompileResult = std::pair<spirv_t, std::string>;

  explicit GlslangWrapper(const Library& library);
  ~GlslangWrapper();

  CompileResult glslToSpirv(const std::string& prettyName,
                            const std::string& source,
                            const std::string& preamble,
                            const std::string& entryPoint,
                            const ShaderStage shaderStage,
                            const SubroutineMap& funcRebindMap,
                            bool use_vulkan_rules);

  GlslangWrapper() = delete;
  GlslangWrapper(const GlslangWrapper&) = delete;
  GlslangWrapper& operator=(const GlslangWrapper&) = delete;

 private:
  const Library& _library;
  GlslangIncluder _includer;
  TBuiltInResource _resources;

  using TShaderUqPtr = std::unique_ptr<glslang::TShader>;
  using TProgramUqPtr = std::unique_ptr<glslang::TProgram>;
};

}  // namespace gfx

#endif  // GFXDRIVER_SHADER_COMPILER_GLSLANG_WRAPPER_H_