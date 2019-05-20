#include "GlslangWrapper.h"
#include "Library.h"
#include "ResourceLimits.h"
#include "TShaderImpl.h"

#include "../RenderError.h"

#include <SPIRV/GLSL.std.450.h>
#include <SPIRV/GlslangToSpv.h>
#include <spirv-tools/libspirv.h>

namespace GfxDriver {

namespace {
static EShLanguage shader_stage_to_glslang_enum(ShaderStage eStage) {
  switch (eStage) {
    case ShaderStage::kVertex:
      return EShLangVertex;
    case ShaderStage::kFragment:
      return EShLangFragment;
    case ShaderStage::kGeometry:
      return EShLangGeometry;
    case ShaderStage::kTessControl:
      return EShLangTessControl;
    case ShaderStage::kTessEval:
      return EShLangTessEvaluation;
    case ShaderStage::kCompute:
      return EShLangCompute;
  }
  THROW_RUNTIME_EX("Unknown shader stage");
  return EShLangVertex;
}

}  // namespace

GlslangIncluder::GlslangIncluder(const Library& library) : _library(library) {}

GlslangIncluder::~GlslangIncluder() {
  _resultSet.clear();
}

glslang::TShader::Includer::IncludeResult* GlslangIncluder::includeSystem(
    const char* headerName,
    const char* includerName,
    size_t inclusionDepth) {
  const auto& source = std::get<Library::ItemPos::kCode>(_library.get(headerName));

  if (source.empty()) {
    LOG(ERROR) << "Failed to find shader \'" << headerName << "\' included from \'"
               << includerName << "\'";
    return nullptr;
  }

  // TODO: store lengths
  return _resultSet
      .insert(std::make_unique<IncludeResult>(
          headerName, source.c_str(), source.size(), nullptr))
      .first->get();
}

glslang::TShader::Includer::IncludeResult* GlslangIncluder::includeLocal(
    const char* headerName,
    const char* includerName,
    size_t inclusionDepth) {
  // Support system includes only for now. The glslang parser will automatically call
  // IncludeSystem if this method returns null
  return nullptr;
}

void GlslangIncluder::releaseInclude(glslang::TShader::Includer::IncludeResult* result) {
  if (result != nullptr) {
    for (auto&& r : _resultSet) {
      if (r.get() == result) {
        _resultSet.erase(r);
        return;
      }
    }
  }
}

GlslangWrapper::GlslangWrapper(const Library& library)
    : _library(library)
    , _includer(library)
    // TODO (scb): Get limits from devices and reconcile deltas in the parent driver
    , _resources(DefaultTBuiltInResource) {
  glslang::InitializeProcess();
  _resources = DefaultTBuiltInResource;
}

GlslangWrapper::~GlslangWrapper() {
  glslang::FinalizeProcess();
}

spirv_t GlslangWrapper::glslToSpirv(const std::string& prettyName,
                                    const std::string& shaderSource,
                                    const std::string& preamble,
                                    const std::string& entryPoint,
                                    const ShaderStage shaderStage,
                                    const SubroutineMap& funcRebindMap,
                                    const bool automapLocations) {
  // These may become function parameters in the future so using constexpr
  // instead of #defines
  constexpr bool use_vulkan_rules = false;
  constexpr bool dump_AST = false;
  constexpr bool dump_spv_build_log = false;

  auto shader_stage = shader_stage_to_glslang_enum(shaderStage);
  auto shader = std::make_unique<TShaderImpl>(shader_stage);

  // We embed the #version tag in the preamble string, which conflicts with
  // glslang's handling of its integrated preamble feature, so we just use the preamble
  // as the first string in the string array.
  std::array<const char*, 2> strings{preamble.c_str(), shaderSource.c_str()};
  std::array<int, 2> lengths{static_cast<int>(preamble.size()),
                             static_cast<int>(shaderSource.size())};
  spirv_t rtn_spirv;

  shader->setStringsWithLengths(strings.data(), lengths.data(), 2);
  if (!entryPoint.empty()) {
    // These both need to be set if source language is GLSL (HLSL is different)
    shader->setEntryPoint(entryPoint.c_str());
    shader->setSourceEntryPoint(entryPoint.c_str());
  }

  EShMessages messages = EShMsgSpvRules;
  if (use_vulkan_rules) {
    messages = (EShMessages)(messages | EShMsgVulkanRules);
  }
  if (dump_AST) {
    messages = (EShMessages)(messages | EShMsgAST);
  }

  shader->setAutoMapLocations(automapLocations);
  if (!shader->parse(&_resources, 100, ECoreProfile, false, false, messages, _includer)) {
    // Just log the error but don't throw yet. This allows ShaderManager to save artifacts
    // and handle the error
    LOG(ERROR) << "Error parsing shader \"" << prettyName << "\":\n"
               << shader->getInfoLog() << "\nPreamble:\n"
               << preamble << "End Preamble\n"
               << "\nShader Source:\n"
               << shaderSource << "\nEnd Shader Source\n";
    return rtn_spirv;
  }

  if (!funcRebindMap.empty()) {
    shader->rebindCalls(funcRebindMap);
  }

  auto program = std::make_unique<glslang::TProgram>();

  program->addShader(shader.get());

  if (!program->link(messages)) {
    LOG(ERROR) << "Error linking shader program:\n" << program->getInfoLog();
    return rtn_spirv;
  }

  if (!program->getIntermediate(shader_stage)) {
    LOG(ERROR) << "Error generating IR for shader program:\n" << program->getInfoLog();
    return rtn_spirv;
  }

  if (!program->buildReflection()) {
    LOG(ERROR) << "Error building reflection data for shader program:\n"
               << program->getInfoLog();
    return rtn_spirv;
  }

  if (dump_AST) {
    LOG(INFO) << program->getInfoDebugLog();
  }

  spv::SpvBuildLogger spv_logger;
  glslang::GlslangToSpv(*program->getIntermediate(shader_stage), rtn_spirv, &spv_logger);

  if (dump_spv_build_log) {
    LOG(INFO) << "Spirv build log:";
    LOG(INFO) << spv_logger.getAllMessages();
  }

  // cleanup and check result before returning
  program = nullptr;
  shader = nullptr;

  RUNTIME_EX_ASSERT(
      !rtn_spirv.empty(),
      "Spirv generation from IR failed. Spirv build log: " + spv_logger.getAllMessages());
  return rtn_spirv;
}

void GlslangWrapper::outputSpvBin(const spirv_t& spirv,
                                  const std::string& filename) const {
  glslang::OutputSpvBin(spirv, filename.c_str());
}

}  // namespace GfxDriver
