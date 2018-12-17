#include "GlslangWrapper.h"
#include "Library.h"
#include "ResourceLimits.h"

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

#define AST_WALK_TRAVERSER 0
#define AST_WALK_AUTO 0
#define OUTPUT_SPIRV_BINARY 0
#define OUTPUT_SPIRV_DISASSEMBLY 0

#if AST_WALK_TRAVERSER
#include <glslang/Include/intermediate.h>
#include <glslang/MachineIndependent/localintermediate.h>
#endif  // AST_WALK

namespace GfxDriver {
namespace ShaderCompiler {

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

#if AST_WALK_TRAVERSER
class AstVisitor : public glslang::TIntermTraverser {
 public:
  AstVisitor(bool preVisit = true,
             bool inVisit = false,
             bool postVisit = false,
             bool rightToLeft = false);

  virtual ~AstVisitor() { ; }

  void visitSymbol(glslang::TIntermSymbol*) override final;
  void visitConstantUnion(glslang::TIntermConstantUnion*) override final;
  bool visitBinary(glslang::TVisit, glslang::TIntermBinary*) override final;
  bool visitUnary(glslang::TVisit, glslang::TIntermUnary*) override final;
  bool visitSelection(glslang::TVisit, glslang::TIntermSelection*) override final;
  bool visitAggregate(glslang::TVisit, glslang::TIntermAggregate*) override final;
  bool visitLoop(glslang::TVisit, glslang::TIntermLoop*) override final;
  bool visitBranch(glslang::TVisit, glslang::TIntermBranch*) override final;
  bool visitSwitch(glslang::TVisit, glslang::TIntermSwitch*) override final;
};
AstVisitor::AstVisitor(bool preVisit /* = true */,
                       bool inVisit /* = false */,
                       bool postVisit /* = false */,
                       bool rightToLeft /* = false */)
    : glslang::TIntermTraverser(preVisit, inVisit, postVisit, rightToLeft) {}
void AstVisitor::visitSymbol(glslang::TIntermSymbol* sym) {
  LOG(INFO) << std::string(depth, ' ') << "visitSymbol: " << sym->getName();
}
void AstVisitor::visitConstantUnion(glslang::TIntermConstantUnion* cu) {
  LOG(INFO) << std::string(depth, ' ')
            << "visitConstantUnion: " << cu->getCompleteString();
}
bool AstVisitor::visitBinary(glslang::TVisit v, glslang::TIntermBinary* bi) {
  LOG(INFO) << std::string(depth, ' ') << "visitBinary: " << bi->getCompleteString();
  return true;
}
bool AstVisitor::visitUnary(glslang::TVisit v, glslang::TIntermUnary* unary) {
  LOG(INFO) << std::string(depth, ' ') << "visitUnary: " << unary->getCompleteString();
  return true;
}
bool AstVisitor::visitSelection(glslang::TVisit v, glslang::TIntermSelection* sel) {
  LOG(INFO) << std::string(depth, ' ') << "visitSelection: " << sel->getCompleteString();
  return true;
}
bool AstVisitor::visitAggregate(glslang::TVisit v, glslang::TIntermAggregate* agg) {
  std::string opname;
  switch (agg->getOp()) {
    case glslang::EOpSequence:
      opname = "Sequence";
      break;
    case glslang::EOpLinkerObjects:
      opname = "Linker Objects";
      break;
    case glslang::EOpFunctionCall:
      opname = "Function Call";
      break;
    case glslang::EOpFunction:
      opname = "Function";
      break;
    case glslang::EOpParameters:
      opname = "Parameters";
      break;
    default:
      opname = "Unknown operator type";
      break;
  }
  LOG(INFO) << depth << ' ' << "visitAggregate: " << opname << ": " << agg->getName();

  return true;
}
bool AstVisitor::visitLoop(glslang::TVisit v, glslang::TIntermLoop* l) {
  LOG(INFO) << std::string(depth, ' ') << "visitLoop: ";
  return true;
}
bool AstVisitor::visitBranch(glslang::TVisit v, glslang::TIntermBranch* b) {
  LOG(INFO) << std::string(depth, ' ') << "visitBranch";
  return true;
}
bool AstVisitor::visitSwitch(glslang::TVisit v, glslang::TIntermSwitch* s) {
  LOG(INFO) << std::string(depth, ' ') << "visitSwitch";
  return true;
}
#endif  // AST_WALK_TRAVERSER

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

void GlslangWrapper::_setParseEnvironment(glslang::TShader* shader) {
  // TODO(scb): This is all crazy confusing, and perhaps irrelevant since it's effect
  // is to override stuff that is magically set by the EShMessage system already.
  // Will revisit when I'm more comfortable with the innards of glslang and have
  // a better idea if it will be useful or simplify anything.

  // shader->setEnvInput(glslang::EShSourceGlsl, eShaderStage,
  // glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);

  // shader->setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
  // shader->setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);

  // shader->setEnvInput(glslang::EShSourceGlsl, eShaderStage,
  // glslang::EShClientVulkan, EShTargetVulkan_1_0);
}

bool GlslangWrapper::glslToSpirv(const std::string& shaderSource,
                                 const std::string& preamble,
                                 EShLanguage eShaderStage,
                                 Spirv* outSpirv,
                                 bool automapLocations,
                                 bool useSpvRules,
                                 bool useVulkanRules,
                                 bool dumpAST,
                                 bool saveDisassembly) {
  constexpr int default_version = 100;
  auto shader = std::make_unique<glslang::TShader>(eShaderStage);
  auto cstr = shaderSource.c_str();
  int len = static_cast<int>(shaderSource.size());

  shader->setStringsWithLengths(&cstr, &len, 1);
  shader->setPreamble(preamble.c_str());

  EShMessages messages = EShMsgDefault;
  if (useSpvRules || useVulkanRules) {
    messages = (EShMessages)(messages | EShMsgSpvRules);
  }
  if (useVulkanRules) {
    messages = (EShMessages)(messages | EShMsgVulkanRules);
  }
  if (dumpAST) {
    messages = (EShMessages)(messages | EShMsgAST);
  }

  shader->getIntermediate()->setAutoMapLocations(automapLocations);

  if (!shader->parse(&_resources,
                     default_version,
                     ECoreProfile,
                     false,
                     false,
                     messages,
                     _includer)) {
    LOG(ERROR) << "Error parsing shader:\n"
               << shader->getInfoLog() << "\nPreamble:\n"
               << preamble << "End Preamble\n"
               << "\nShader Source:\n"
               << shaderSource << "\nEnd Shader Source:\n";
    return false;
  }

  auto program = std::make_unique<glslang::TProgram>();

  program->addShader(shader.get());

  if (!program->link(messages)) {
    LOG(ERROR) << "Error linking shader program:\n" << program->getInfoLog();
    return false;
  }

  if (!program->getIntermediate(eShaderStage)) {
    LOG(ERROR) << "Error generating IR for shader program:\n" << program->getInfoLog();
    return false;
  }

  if (!program->buildReflection()) {
    LOG(ERROR) << "Error building reflection data for shader program:\n"
               << program->getInfoLog();
    return false;
  }

  if (dumpAST) {
    LOG(INFO) << program->getInfoDebugLog();
  }

  if (outSpirv != nullptr) {
    glslang::GlslangToSpv(*program->getIntermediate(eShaderStage), *outSpirv);

    if (saveDisassembly && !outSpirv->empty()) {
      struct passwd* pw = getpwuid(getuid());
      std::string home_dir(pw->pw_dir);
      std::string disassembly_filename(home_dir + "/temp/" +
                                       get_name_from_stage(eShaderStage) + ".spvdis.txt");
      std::fstream file;
      file.open(disassembly_filename, std::fstream::out);
      if (file.is_open()) {
        LOG(INFO) << "Writing SPIR-V disassembly to \'" << disassembly_filename << "\'";
        spv::Disassemble(file, *outSpirv);
        file.close();
      } else {
        LOG(ERROR) << "Failed to open file \'" << disassembly_filename << "\'";
      }
    }
  } else {
    LOG(INFO) << "Shader passed glslang validation";
  }

  program = nullptr;
  shader = nullptr;

  return true;
}

}  // namespace ShaderCompiler
}  // namespace GfxDriver
