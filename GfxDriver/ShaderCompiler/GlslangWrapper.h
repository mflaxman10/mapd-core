#pragma once

#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <glslang/Public/ShaderLang.h>

#include "GfxDriver/ShaderCompiler/Types.h"
#include "GfxDriver/Types.h"

namespace gfx {

class GlslangIncluder : public glslang::TShader::Includer {
 public:
  explicit GlslangIncluder(const Library& library);
  ~GlslangIncluder() override;

  // TODO(scb): any use for system vs local (currently both are treated the same)?
  IncludeResult* includeSystem(const char* header_name,
                               const char* includer_name,
                               size_t inclusion_depth) final;
  IncludeResult* includeLocal(const char* header_name,
                              const char* includer_name,
                              size_t inclusion_depth) final;

  void releaseInclude(IncludeResult*) final;

  GlslangIncluder() = delete;

 private:
  using IncludeResultUqPtr = std::unique_ptr<IncludeResult>;
  using IncludeResultSet = std::set<IncludeResultUqPtr>;

  IncludeResultSet result_set_;
  const Library& library_;
};

class GlslangWrapper {
 public:
  using CompileResult = std::pair<spirv_t, std::string>;

  explicit GlslangWrapper(const Library& library);
  ~GlslangWrapper();

  CompileResult glslToSpirv(const std::string& pretty_name,
                            const std::string& source,
                            const std::string& preamble,
                            const std::string& entry_point,
                            const ShaderStage shader_stage,
                            const SubroutineMap& func_rebind_map,
                            bool use_vulkan_rules);

  GlslangWrapper() = delete;
  GlslangWrapper(const GlslangWrapper&) = delete;
  GlslangWrapper& operator=(const GlslangWrapper&) = delete;

 private:
  const Library& library_;
  GlslangIncluder includer_;
  TBuiltInResource resources_;

  using TShaderUqPtr = std::unique_ptr<glslang::TShader>;
  using TProgramUqPtr = std::unique_ptr<glslang::TProgram>;
};

}  // namespace gfx