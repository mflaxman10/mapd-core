#include "GfxDriver/ShaderCompiler/GlslangWrapper.h"

#include <SPIRV/GLSL.std.450.h>
#include <SPIRV/GlslangToSpv.h>
#include <glslang/MachineIndependent/iomapper.h>
#include <spirv-tools/libspirv.h>

#include "GfxDriver/RenderError.h"
#include "GfxDriver/ShaderCompiler/Library.h"
#include "GfxDriver/ShaderCompiler/ResourceLimits.h"
#include "GfxDriver/ShaderCompiler/ShaderRedecorator.h"
#include "GfxDriver/ShaderCompiler/TShaderIRUtils.h"

namespace gfx {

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

//
// GlslangIncluder
//

GlslangIncluder::GlslangIncluder(const Library& library) : library_(library) {}

GlslangIncluder::~GlslangIncluder() {
  result_set_.clear();
}

glslang::TShader::Includer::IncludeResult* GlslangIncluder::includeSystem(
    const char* header_name,
    const char* includer_name,
    size_t inclusion_depth) {
  const auto& source = std::get<Library::ItemPos::kCode>(library_.get(header_name));

  if (source.empty()) {
    LOG(ERROR) << "Failed to find shader \'" << header_name << "\' included from \'"
               << includer_name << "\'";
    return nullptr;
  }

  // TODO: store lengths
  return result_set_
      .insert(std::make_unique<IncludeResult>(
          header_name, source.c_str(), source.size(), nullptr))
      .first->get();
}

glslang::TShader::Includer::IncludeResult* GlslangIncluder::includeLocal(
    const char* header_name,
    const char* includer_name,
    size_t inclusion_depth) {
  // Support system includes only for now. The glslang parser will automatically call
  // IncludeSystem if this method returns null
  return nullptr;
}

void GlslangIncluder::releaseInclude(glslang::TShader::Includer::IncludeResult* result) {
  if (result != nullptr) {
    for (auto&& r : result_set_) {
      if (r.get() == result) {
        result_set_.erase(r);
        return;
      }
    }
  }
}

//
// DefaultIoMapResolver
//
#if GLSLANG_MINOR_VERSION > 11

class DefaultIoMapResolver : public glslang::TIoMapResolver {
 public:
  explicit DefaultIoMapResolver(bool use_vulkan_rules)
      : use_vulkan_rules_(use_vulkan_rules) {}
  DefaultIoMapResolver() = delete;
  ~DefaultIoMapResolver() override = default;

  bool validateBinding(EShLanguage stage, glslang::TVarEntryInfo& ent) override {
    return true;
  }

  int resolveBinding(EShLanguage stage, glslang::TVarEntryInfo& ent) override {
    if (!ent.symbol->getType().getQualifier().hasBinding()) {
      return ent.newBinding = ShaderRedecorator::kUninitializedDecoration;
    }
    return -1;
  }

  int resolveSet(EShLanguage stage, glslang::TVarEntryInfo& ent) override {
    if (use_vulkan_rules_) {
      if (!ent.symbol->getType().getQualifier().hasSet()) {
        return ent.newBinding = ShaderRedecorator::kUninitializedDecoration;
      }
    }
    return -1;
  }

  int resolveUniformLocation(EShLanguage stage, glslang::TVarEntryInfo& ent) override {
    // we have no regular (non-opaque) uniforms
    // opaque uniforms (samplers, images) have binding, not location
    return -1;
  }

  bool validateInOut(EShLanguage stage, glslang::TVarEntryInfo& ent) override {
    return true;
  }

  int resolveInOutLocation(EShLanguage stage, glslang::TVarEntryInfo& ent) override {
    // assign only non-built-in vertex shader pipeline inputs
    auto const& type = ent.symbol->getType();
    if (!type.getQualifier().hasLocation()) {
      auto const& name = ent.symbol->getName();
      if (stage == EShLangVertex && type.getQualifier().isPipeInput() && !name.empty() &&
          std::string(name).substr(0, 3) != "gl_") {
        return ent.newLocation = ShaderRedecorator::kUninitializedDecoration;
      }
    }
    return ent.newLocation = -1;
  }

  int resolveInOutComponent(EShLanguage stage, glslang::TVarEntryInfo& ent) override {
    // do not assign
    return -1;
  }

  int resolveInOutIndex(EShLanguage stage, glslang::TVarEntryInfo& ent) override {
    // do not assign
    return -1;
  }

  // all the rest, do nothing
  void notifyBinding(EShLanguage stage, glslang::TVarEntryInfo& ent) override {}
  void notifyInOut(EShLanguage stage, glslang::TVarEntryInfo& ent) override {}
  void endNotifications(EShLanguage stage) override {}
  void beginNotifications(EShLanguage stage) override {}
  void beginResolve(EShLanguage stage) override {}
  void endResolve(EShLanguage stage) override {}

  // Added with update to 7.12.3352
  // These facilitate auto-mapping of sets / bindings / locations across multiple stages

  // Called by mapIO when it starts its symbol collect for teh given stage
  void beginCollect(EShLanguage stage) override {}
  // Called by mapIO when it has finished the symbol collect
  void endCollect(EShLanguage stage) override {}
  // Called by TSlotCollector to resolve storage locations or bindings
  void reserverStorageSlot(glslang::TVarEntryInfo& ent, TInfoSink& infoSink) override {}
  // Called by TSlotCollector to resolve resource locations or bindings
  void reserverResourceSlot(glslang::TVarEntryInfo& ent, TInfoSink& infoSink) override {}
  // Called by mapIO.addStage to set shader stage mask to mark a stage be added to this
  // pipeline
  void addStage(EShLanguage stage) override {}

 private:
  bool use_vulkan_rules_;
};

#else

class DefaultIoMapResolver : public glslang::TIoMapResolver {
 public:
  explicit DefaultIoMapResolver(bool use_vulkan_rules)
      : use_vulkan_rules_(use_vulkan_rules) {}
  DefaultIoMapResolver() = delete;
  ~DefaultIoMapResolver() override = default;

  bool validateBinding(EShLanguage stage,
                       const char* name,
                       const glslang::TType& type,
                       bool is_live) override {
    return true;
  }

  int resolveBinding(EShLanguage stage,
                     const char* name,
                     const glslang::TType& type,
                     bool is_live) override {
    if (!type.getQualifier().hasBinding()) {
      return ShaderRedecorator::kUninitializedDecoration;
    }
    return -1;
  }

  int resolveSet(EShLanguage stage,
                 const char* name,
                 const glslang::TType& type,
                 bool is_live) override {
    if (use_vulkan_rules_) {
      if (!type.getQualifier().hasSet()) {
        return ShaderRedecorator::kUninitializedDecoration;
      }
    }
    return -1;
  }

  int resolveUniformLocation(EShLanguage stage,
                             const char* name,
                             const glslang::TType& type,
                             bool is_live) override {
    // we have no regular (non-opaque) uniforms
    // opaque uniforms (samplers, images) have binding, not location
    return -1;
  }

  bool validateInOut(EShLanguage stage,
                     const char* name,
                     const glslang::TType& type,
                     bool is_live) override {
    return true;
  }

  int resolveInOutLocation(EShLanguage stage,
                           const char* name,
                           const glslang::TType& type,
                           bool is_live) override {
    // assign only non-built-in vertex shader pipeline inputs
    if (!type.getQualifier().hasLocation()) {
      if (stage == EShLangVertex && type.getQualifier().isPipeInput() && name &&
          std::string(name).substr(0, 3) != "gl_") {
        return ShaderRedecorator::kUninitializedDecoration;
      }
    }
    return -1;
  }

  int resolveInOutComponent(EShLanguage stage,
                            const char* name,
                            const glslang::TType& type,
                            bool is_live) override {
    // do not assign
    return -1;
  }

  int resolveInOutIndex(EShLanguage stage,
                        const char* name,
                        const glslang::TType& type,
                        bool is_live) override {
    // do not assign
    return -1;
  }

  // all the rest, do nothing
  void notifyBinding(EShLanguage stage,
                     const char* name,
                     const glslang::TType& type,
                     bool is_live) override {}
  void notifyInOut(EShLanguage stage,
                   const char* name,
                   const glslang::TType& type,
                   bool is_live) override {}
  void endNotifications(EShLanguage stage) override {}
  void beginNotifications(EShLanguage stage) override {}
  void beginResolve(EShLanguage stage) override {}
  void endResolve(EShLanguage stage) override {}

 private:
  bool use_vulkan_rules_;
};

#endif

//
// GlslangWrapper
//

GlslangWrapper::GlslangWrapper(const Library& library)
    : library_(library)
    , includer_(library)
    // TODO (scb): Get limits from devices and reconcile deltas in the parent driver
    , resources_(DefaultTBuiltInResource) {
  glslang::InitializeProcess();
  resources_ = DefaultTBuiltInResource;
}

GlslangWrapper::~GlslangWrapper() {
  glslang::FinalizeProcess();
}

GlslangWrapper::CompileResult GlslangWrapper::glslToSpirv(
    const std::string& pretty_name,
    const std::string& shader_source,
    const std::string& preamble,
    const std::string& entry_point,
    const ShaderStage in_shader_stage,
    const SubroutineMap& func_rebind_map,
    bool use_vulkan_rules) {
  // These may become function parameters in the future so using constexpr
  // instead of #defines
  constexpr bool dump_AST = false;
  constexpr bool dump_spv_build_log = false;

  auto glslang_shader_stage = shader_stage_to_glslang_enum(in_shader_stage);
  auto shader = std::make_unique<glslang::TShader>(glslang_shader_stage);

  // for Vulkan, append to the preamble to redefine some built-ins
  std::string all_preamble{preamble};
  if (use_vulkan_rules) {
    all_preamble += R"(
        #define gl_VertexID gl_VertexIndex
        #define gl_InstanceID gl_InstanceIndex
        )";
  }

  // We embed the #version tag in the preamble string, which conflicts with
  // glslang's handling of its integrated preamble feature, so we just use the preamble
  // as the first string in the string array.
  std::array<const char*, 2> strings{all_preamble.c_str(), shader_source.c_str()};
  std::array<int, 2> lengths{static_cast<int>(all_preamble.size()),
                             static_cast<int>(shader_source.size())};
  spirv_t rtn_spirv;
  std::string error_string;

  shader->setStringsWithLengths(strings.data(), lengths.data(), 2);
  if (!entry_point.empty()) {
    // These both need to be set if source language is GLSL (HLSL is different)
    shader->setEntryPoint(entry_point.c_str());
    shader->setSourceEntryPoint(entry_point.c_str());
  }

  EShMessages messages = EShMsgSpvRules;
  if (use_vulkan_rules) {
    messages = (EShMessages)(messages | EShMsgVulkanRules);
  }
  if (dump_AST) {
    messages = (EShMessages)(messages | EShMsgAST);
  }

  shader->setAutoMapBindings(true);
  shader->setAutoMapLocations(true);

  if (!shader->parse(&resources_, 100, ECoreProfile, false, false, messages, includer_)) {
    // Just log the error but don't throw yet. This allows ShaderManager to save
    // artifacts and handle the error
    error_string =
        "Error parsing shader \"" + pretty_name + "\":\n" + shader->getInfoLog() + "\n";
#ifndef NDEBUG
    error_string += "Preamble:\n" + all_preamble + "End Preamble\n" +
                    "\nShader Source:\n" + shader_source + "\nEnd Shader Source\n";
#endif
    return {rtn_spirv, error_string};
  }

  if (!func_rebind_map.empty()) {
    rebind_tshader_function_calls(*shader, func_rebind_map);
  }

  auto program = std::make_unique<glslang::TProgram>();

  program->addShader(shader.get());

  // From this point on the Program must be destroyed before Shaders so we'll
  // explicitly null it before returning but just let TShaders go out of scope

  if (!program->link(messages)) {
    error_string = "Error merging shader IR for shader \"" + pretty_name + "\":\n" +
                   program->getInfoLog();
    program = nullptr;
    return {rtn_spirv, error_string};
  }

  if (!program->getIntermediate(glslang_shader_stage)) {
    error_string =
        "Error getting IR for shader \"" + pretty_name + "\":\n" + program->getInfoLog();
    program = nullptr;
    return {rtn_spirv, error_string};
  }

  auto io_map_resolver = std::make_unique<DefaultIoMapResolver>(use_vulkan_rules);
  if (!program->mapIO(io_map_resolver.get())) {
    error_string =
        "Error mapping IO for shader \"" + pretty_name + "\":\n" + program->getInfoLog();
    program = nullptr;
    return {rtn_spirv, error_string};
  }

  if (!program->buildReflection()) {
    error_string = "Error building reflection for shader \"" + pretty_name + "\":\n" +
                   program->getInfoLog();
    program = nullptr;
    return {rtn_spirv, error_string};
  }

  if (dump_AST) {
    LOG(INFO) << program->getInfoDebugLog();
  }

  spv::SpvBuildLogger spv_logger;
  glslang::GlslangToSpv(
      *program->getIntermediate(glslang_shader_stage), rtn_spirv, &spv_logger);

  if (rtn_spirv.empty()) {
    error_string = "Spirv generation from IR failed for shader \"" + pretty_name +
                   "\":\n" + spv_logger.getAllMessages();
  }

  if (dump_spv_build_log) {
    LOG(INFO) << "Spirv build log:";
    LOG(INFO) << spv_logger.getAllMessages();
  }

  // cleanup and check result before returning
  program = nullptr;

  return {rtn_spirv, error_string};
}

}  // namespace gfx
