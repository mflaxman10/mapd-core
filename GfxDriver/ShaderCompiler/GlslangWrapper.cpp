#include "GlslangWrapper.h"
#include "Library.h"
#include "ResourceLimits.h"
#include "TShaderImpl.h"

#include "../RenderError.h"

#include <SPIRV/GLSL.std.450.h>
#include <SPIRV/GlslangToSpv.h>
#include <SPIRV/disassemble.h>
#include <spirv-tools/libspirv.h>

#include <fstream>

#if (!WIN32)
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace GfxDriver {

GlslangIncluder::GlslangIncluder(const Library& library) : _library(library) {}

GlslangIncluder::~GlslangIncluder() {
  _resultSet.clear();
}

glslang::TShader::Includer::IncludeResult* GlslangIncluder::includeSystem(
    const char* headerName,
    const char* includerName,
    size_t inclusionDepth) {
  const auto& source = _library.get(headerName);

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

const char* get_name_from_stage(EShLanguage stage) {
  const char* name;
  switch (stage) {
    case EShLangVertex:
      name = "vert";
      break;
    case EShLangTessControl:
      name = "tesc";
      break;
    case EShLangTessEvaluation:
      name = "tese";
      break;
    case EShLangGeometry:
      name = "geom";
      break;
    case EShLangFragment:
      name = "frag";
      break;
    case EShLangCompute:
      name = "comp";
      break;
    default:
      name = "unknown";
      break;
  }
  return name;
}

spirv_t GlslangWrapper::glslToSpirv(const std::string& shaderSource,
                                    const std::string& preamble,
                                    const EShLanguage eShaderStage,
                                    const SubroutineMap& funcRebindMap,
                                    const bool automapLocations) {
  // These may become function parameters in the future so using constexpr
  // instead of #defines
  constexpr bool use_vulkan_rules = false;
  constexpr bool dump_AST = false;
  constexpr bool save_disassembly = false;
  constexpr bool dump_spv_build_log = false;

  auto shader = std::make_unique<TShaderImpl>(eShaderStage);

  // We embed the #version tag in the preamble string, which conflicts with
  // glslang's handling of its integrated preamble feature, so we just use the preamble
  // as the first string in the string array.
  std::array<const char*, 2> strings{preamble.c_str(), shaderSource.c_str()};
  std::array<int, 2> lengths{static_cast<int>(preamble.size()),
                             static_cast<int>(shaderSource.size())};
  spirv_t rtn_spirv;

  shader->setStringsWithLengths(strings.data(), lengths.data(), 2);

  EShMessages messages = EShMsgSpvRules;
  if (use_vulkan_rules) {
    messages = (EShMessages)(messages | EShMsgVulkanRules);
  }
  if (dump_AST) {
    messages = (EShMessages)(messages | EShMsgAST);
  }

  shader->setAutoMapLocations(automapLocations);
  if (!shader->parse(&_resources, 100, ECoreProfile, false, false, messages, _includer)) {
    LOG(ERROR) << "Error parsing shader:\n"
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

  if (!program->getIntermediate(eShaderStage)) {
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
  glslang::GlslangToSpv(*program->getIntermediate(eShaderStage), rtn_spirv, &spv_logger);

  if (dump_spv_build_log) {
    LOG(INFO) << "Spirv build log:";
    LOG(INFO) << spv_logger.getAllMessages();
  }

  if (save_disassembly && !rtn_spirv.empty()) {
    struct passwd* pw = getpwuid(getuid());
    std::string home_dir(pw->pw_dir);
    std::string disassembly_filename(home_dir + "/temp/" +
                                     get_name_from_stage(eShaderStage) + ".spvdis.txt");
    std::fstream file;
    file.open(disassembly_filename, std::fstream::out);
    if (file.is_open()) {
      LOG(INFO) << "Writing SPIR-V disassembly to \'" << disassembly_filename << "\'";
      spv::Disassemble(file, rtn_spirv);
      file.close();
    } else {
      LOG(ERROR) << "Failed to open file \'" << disassembly_filename << "\'";
    }
  }

  // cleanup and check result before returning
  program = nullptr;
  shader = nullptr;

  RUNTIME_EX_ASSERT(
      !rtn_spirv.empty(),
      "Spirv generation from IR failed. Spirv build log: " + spv_logger.getAllMessages());
  return rtn_spirv;
}

}  // namespace GfxDriver
