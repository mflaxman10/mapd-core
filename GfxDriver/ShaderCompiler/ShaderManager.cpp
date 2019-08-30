#include "ShaderManager.h"
#include "../RenderError.h"
#include "GlslangWrapper.h"
#include "JSONSchemas.h"
#include "Library.h"
#include "ShaderReflection.h"
#include "SpirvArtifacts.h"

// string manipulation
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>

#include <functional>
#include <regex>
#include <utility>

// path management for builder serialization
// TODO(scb) std::filesystem all the things
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>
#include <fstream>
#include <iomanip>

#include <rapidjson/document.h>
#include <rapidjson/error/en.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/schema.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

// WIP spirv-opt support
#define USE_SPIRV_OPT 0

#if USE_SPIRV_OPT
#include <spirv-tools/optimizer.hpp>
#endif

namespace GfxDriver {

namespace {

std::string stage_to_extension(ShaderStage stage) {
  switch (stage) {
    case ShaderStage::kVertex:
      return "vert";
    case ShaderStage::kFragment:
      return "frag";
    case ShaderStage::kGeometry:
      return "geom";
    case ShaderStage::kTessControl:
      return "tesc";
    case ShaderStage::kTessEval:
      return "tese";
    case ShaderStage::kCompute:
      return "comp";
  }
  return "";
}

std::string stage_to_header_comment(ShaderStage stage) {
  switch (stage) {
    case ShaderStage::kVertex:
      return "// VERTEX SHADER\n";
    case ShaderStage::kFragment:
      return "// FRAGMENT SHADER\n";
    case ShaderStage::kGeometry:
      return "// GEOMETRY SHADER\n";
    case ShaderStage::kTessControl:
      return "// TESS CONTROL SHADER\n";
    case ShaderStage::kTessEval:
      return "// TESS EVALUATION SHADER\n";
    case ShaderStage::kCompute:
      return "// COMPUTE SHADER\n";
  }
  return "";
}

ShaderStage template_type_to_shader_stage(Library::TemplateType type) {
  switch (type) {
    case Library::TemplateType::kVertex:
      return ShaderStage::kVertex;
    case Library::TemplateType::kFragment:
      return ShaderStage::kFragment;
    case Library::TemplateType::kGeometry:
      return ShaderStage::kGeometry;
    case Library::TemplateType::kTessEval:
      return ShaderStage::kTessEval;
    case Library::TemplateType::kTessControl:
      return ShaderStage::kTessControl;
    case Library::TemplateType::kCompute:
      return ShaderStage::kCompute;
    // TODO(scb) need to handle this better without breaking
    // the ShaderStage enum
    case Library::TemplateType::kGlsl:
      return ShaderStage::kVertex;
  }
  return ShaderStage::kVertex;
}

//
// Builder implementation (internal / private)
//
// TODO(scb): make Builder concrete and pimpl this to isolate the interface
class BuilderImpl : public ShaderManager::Builder {
 public:
  // Simple cache
  // TODO(scb) I forsee needing the cache to be detachable from the Builder
  // as both grow more complex. The cache itself should remain opaque outside
  // the compiler infrastructure. For now keeping it tucked away here works fine
  struct Cache {
    spirv_t spirv;
    std::string glsl;
    ShaderReflection reflection;
    bool isValid = false;
  };

  enum class OpType {
    kAddPreamble,
    kReplaceFirstTag,
    kReplaceAllTags,
    kReplaceAll,
    kPrependTemplate,
    kReplaceTemplate,
    kInsertBeforeFunc,
    kReplaceFuncCall,
    kReplaceFuncDef
  };

  explicit BuilderImpl(const Library::Item& libraryItem,
                       Requires req,
                       const std::string& entryPoint,
                       const bool enableSpirv);

  ~BuilderImpl() override;

  // from Builder
  bool isSpirvEnabled() const final;

  ShaderStage getShaderStage() const final;
  const std::string& getEntryPoint() const final;

  // makeTag will be deprecated. Do not add it to anything new!
  std::string makeTag(const std::string& name) const final;

  void addPreambleString(std::string str) final;

  void replaceAll(std::string searchStr, std::string newStr) final;

  void replaceFirstTag(std::string tagStr, std::string newStr) final;
  void replaceAllTags(std::string tagStr, std::string newStr) final;
  void prependTemplate(std::string templateName) final;
  void replaceTagWithTemplate(std::string tagStr, std::string templateName) final;

  void setAttributeType(const std::string& name, bool isUniform) final;
  void setPropertyInOutTypes(const std::string& propName,
                             const GL::BaseTypeGL& inType,
                             const GL::BaseTypeGL& outType) final;

  void insertBeforeFunction(std::string searchStr, std::string newStr) final;
  void replaceFunctionCall(std::string origSig, std::string newSig) final;
  void replaceFunctionDefinition(std::string funcName,
                                 std::string newBody,
                                 bool isRequired) final;
  void addSubroutineBinding(std::string call, std::string target, bool isRequired) final;
  const SubroutineMap& getSubroutineMap() const final;

 private:
  // Be sure to update ShaderManager::clone() when adding stashes here
  const Library::Item _libraryItem;
  ShaderStage _shaderStage;
  Requires _requires;
  std::string _entryPoint;

  // Added for ProjectionShader updating. DO NOT USE
  bool _enableSpirv;

  enum OpPos { kType, kStr1, kStr2, kRequired };

  using Operator = std::tuple<OpType, std::string, std::string, bool>;

  void _addOperator(OpType type,
                    std::string str1 = std::string(),
                    std::string str2 = std::string(),
                    bool isRequired = false);
  void _clearCache();

  std::vector<Operator> _opList;
  SubroutineMap _subroutineMap;
  Cache _cache;

  friend class ::GfxDriver::ShaderManager;
};

constexpr char tag_open = '<';
constexpr char tag_close = '>';
std::string make_tag_string(const std::string& tag_base) {
  return std::string(tag_open + tag_base + tag_close);
}

BuilderImpl::BuilderImpl(const Library::Item& libItem,
                         Requires requires,
                         const std::string& entryPoint,
                         const bool enableSpirv)
    : _libraryItem(libItem)
    , _shaderStage(
          template_type_to_shader_stage(std::get<Library::ItemPos::kType>(libItem)))
    , _requires(requires)
    , _entryPoint(entryPoint)
    , _enableSpirv(enableSpirv) {}

BuilderImpl::~BuilderImpl() {}

void BuilderImpl::_addOperator(OpType type,
                               std::string str1,
                               std::string str2,
                               bool isRequired) {
  // reset the cache
  _cache.isValid = false;
  // TODO(isRequired to std::optional)
  _opList.emplace_back(type, std::move(str1), std::move(str2), isRequired);
}

void BuilderImpl::_clearCache() {
  _cache.isValid = false;
  _cache.glsl.clear();
  _cache.glsl.shrink_to_fit();
  _cache.spirv.resize(0);
  _cache.spirv.shrink_to_fit();
}

bool BuilderImpl::isSpirvEnabled() const {
  return _enableSpirv;
}

ShaderStage BuilderImpl::getShaderStage() const {
  return _shaderStage;
}

const std::string& BuilderImpl::getEntryPoint() const {
  return _entryPoint;
}

std::string BuilderImpl::makeTag(const std::string& name) const {
  return make_tag_string(name);
}

void BuilderImpl::addPreambleString(std::string str) {
  _addOperator(OpType::kAddPreamble, std::move(str));
}

void BuilderImpl::replaceAll(std::string searchStr, std::string newStr) {
  _addOperator(OpType::kReplaceAll, std::move(searchStr), std::move(newStr));
}

void BuilderImpl::replaceFirstTag(std::string tagStr, std::string newStr) {
  _addOperator(OpType::kReplaceFirstTag, std::move(tagStr), std::move(newStr));
}

void BuilderImpl::replaceAllTags(std::string tagStr, std::string newStr) {
  _addOperator(OpType::kReplaceAllTags, std::move(tagStr), std::move(newStr));
}

void BuilderImpl::prependTemplate(std::string nameStr) {
  _addOperator(OpType::kPrependTemplate, std::move(nameStr));
}

void BuilderImpl::replaceTagWithTemplate(std::string tagStr, std::string templateName) {
  _addOperator(OpType::kReplaceTemplate, std::move(tagStr), std::move(templateName));
}

void BuilderImpl::setAttributeType(const std::string& name, bool isUniform) {
  replaceFirstTag(std::string("useU") + name, (isUniform ? "1" : "0"));
}

void BuilderImpl::setPropertyInOutTypes(const std::string& propName,
                                        const ::GfxDriver::GL::BaseTypeGL& inType,
                                        const ::GfxDriver::GL::BaseTypeGL& outType) {
  std::string in_name("inT" + propName);
  replaceFirstTag(in_name + "Type", inType.glslType());
  replaceFirstTag(in_name + "Enum",
                  std::to_string(static_cast<int>(inType.glslGLType())));

  std::string out_name = ("outT" + propName);
  replaceFirstTag(out_name + "Type", outType.glslType());
  replaceFirstTag(out_name + "Enum",
                  std::to_string(static_cast<int>(outType.glslGLType())));
}

void BuilderImpl::insertBeforeFunction(std::string searchStr, std::string newStr) {
  _addOperator(OpType::kInsertBeforeFunc, std::move(searchStr), std::move(newStr));
}

void BuilderImpl::replaceFunctionCall(std::string origSig, std::string newSig) {
  _addOperator(OpType::kReplaceFuncCall, std::move(origSig), std::move(newSig));
}

void BuilderImpl::replaceFunctionDefinition(std::string name,
                                            std::string body,
                                            bool isRequired) {
  _addOperator(OpType::kReplaceFuncDef, std::move(name), std::move(body), isRequired);
}

void BuilderImpl::addSubroutineBinding(std::string call,
                                       std::string target,
                                       bool isRequired) {
  _cache.isValid = false;
  _subroutineMap[call] = {target, isRequired};
}

const SubroutineMap& BuilderImpl::getSubroutineMap() const {
  return _subroutineMap;
}

using str_itr = std::string::iterator;
using str_itr_range = boost::iterator_range<str_itr>;

str_itr_range get_function_bounds(std::string& codeStr, const std::string& funcName) {
  std::string regex_str = R"(\h*\w+\h+)" + funcName + R"(\h*\([\w\h\v,]*\)\h*\v*\{)";
  boost::regex func_signature_regex(regex_str);

  auto signature_range = boost::find_regex(codeStr, func_signature_regex);

  if (signature_range.empty()) {
    return signature_range;
  }

  auto last_itr = signature_range.end();
  std::vector<str_itr> scope_stack = {last_itr - 1};

  size_t curr_pos = signature_range.end() - codeStr.begin();
  while ((curr_pos = codeStr.find_first_of("{}", curr_pos)) != std::string::npos) {
    if (codeStr[curr_pos] == '{') {
      scope_stack.push_back(codeStr.begin() + curr_pos);
    } else {
      // found a '}'
      scope_stack.pop_back();
      if (scope_stack.empty()) {
        last_itr = codeStr.begin() + curr_pos + 1;
        break;
      }
    }
    curr_pos += 1;
  }

  if (!scope_stack.empty()) {
    // return an empty range
    return str_itr_range();
  }

  return str_itr_range(signature_range.begin(), last_itr);
}

// TODO: GLSL version constant. See also spirv-opt and spirv-cross usages
// TODO: string_view all the things
constexpr char spirv_shader_header[] = R"(#version 450 core
#extension GL_EXT_shader_explicit_arithmetic_types : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_ARB_gpu_shader_int64 : require
)";

// TODO: string_view
static std::string glsl_shader_header("#version 450 core\n");

std::string library_item_to_filename(const Library::Item& item) {
  std::string template_name(std::get<Library::ItemPos::kName>(item));
  auto stage = template_type_to_shader_stage(std::get<Library::ItemPos::kType>(item));
  // strip internal path from base template name
  std::size_t pos = template_name.find_last_of("/");
  std::string basename =
      pos != std::string::npos ? template_name.substr(pos + 1) : template_name;
  // pop off any extension and add one based on shader stage. These are likely
  // identical but some have ".glsl" which isn't helpful
  return basename.substr(0, basename.find_first_of(".")) + "." +
         stage_to_extension(stage);
}

#if USE_SPIRV_OPT
// WIP spirv-opt integration
spirv_t optimize_spirv(const spirv_t& spirv_in) {
  spirv_t opt_spv;
  LOG(INFO) << "Optimizing Spir-V";
  spv_target_env env = SPV_ENV_OPENGL_4_5;
  auto log_spv_msg = [](spv_message_level_t level,
                        const char* source,
                        const spv_position_t&,
                        const char* m) {
    switch (level) {
      case SPV_MSG_FATAL:
      case SPV_MSG_INTERNAL_ERROR:
      case SPV_MSG_ERROR:
        LOG(ERROR) << "Spirv-tools error: " << m << " Source: " << source;
        break;
      case SPV_MSG_WARNING:
        LOG(WARNING) << "Spirv-tools warning: " << m << "Source: " << source;
        break;
      case SPV_MSG_INFO:
        // TODO(scb): separate logfile support?
        VLOG(2) << "Spirv-tools: " << m;
        break;
      default:
        // TODO(scb): separate logfile support?
        VLOG(2) << "Spirv-tools: " << m;
    }
  };
  ::spvtools::Optimizer opt(env);
  opt.RegisterPerformancePasses().SetMessageConsumer(log_spv_msg);
  opt.Run(spirv_in.data(), spirv_in.size(), &opt_spv);

  return opt_spv;
}
#endif  // USE_SPIRV_OPT

}  // namespace

//
// ShaderManager
//
ShaderManager::ShaderManager(LibraryUqPtr library, bool enableSpirv)
    : _library(std::move(library))
    , _enableSpirv(enableSpirv)
    , _canSaveArtifacts(false)
    , _alwaysSaveArtifacts(ShaderArtifactTypeBits::kNone) {
  CHECK(_library);
  _glslangWrapper = std::make_unique<GlslangWrapper>(*_library);
  if ((_canSaveArtifacts = shader_artifacts_enabled_in_build()) == true) {
    _artifactPath = get_artifact_pathname();
    _canSaveArtifacts = !_artifactPath.empty();
    LOG_IF(INFO, _canSaveArtifacts)
        << "Shader artifact path: \"" << _artifactPath << "\"";

    // sanity check artifact setup
    _alwaysSaveArtifacts = is_always_save_artifacts_enabled();
    if (_alwaysSaveArtifacts != ShaderArtifactTypeBits::kNone) {
      LOG(INFO) << "Always save shader artifacts enabled";
      if (!_canSaveArtifacts) {
        LOG(WARNING) << "Artifact path is invalid or empty!!!";
        _alwaysSaveArtifacts = ShaderArtifactTypeBits::kNone;
      }
    }
  }
}

ShaderManager::~ShaderManager() {
  _glslangWrapper = nullptr;
  _library = nullptr;
}

bool ShaderManager::isSpirvEnabled() const {
  return _enableSpirv;
}

void ShaderManager::init(const std::string& typeDefinesMacro,
                         const std::string& extensionStr) {
  _typeDefinesMacro = typeDefinesMacro;
  _extensionStr = extensionStr;
  _library->add("Marks/typeDefines.glsl", "glsl", "glsl", _typeDefinesMacro);
}

const std::string& ShaderManager::getTemplate(const std::string& internalPath) const {
  CHECK(_library);
  return std::get<Library::ItemPos::kCode>(_library->get(internalPath));
}

ShaderManager::ProcessResult ShaderManager::_processOperators(
    const Builder& builder,
    SubroutineMap* rebindMap) const {
  const auto impl = dynamic_cast<const BuilderImpl*>(&builder);
  CHECK(impl);

  std::string output = std::get<Library::ItemPos::kCode>(impl->_libraryItem);
  CHECK(!output.empty());

  std::string local_preamble;
  using OpType = BuilderImpl::OpType;
  using Pos = BuilderImpl::OpPos;

  for (const auto& op : impl->_opList) {
    switch (std::get<Pos::kType>(op)) {
      case OpType::kAddPreamble:
        // assume these are rare
        local_preamble.append(std::get<Pos::kStr1>(op));
        break;
      case OpType::kReplaceFirstTag:
        boost::replace_first(
            output, make_tag_string(std::get<Pos::kStr1>(op)), std::get<Pos::kStr2>(op));
        break;
      case OpType::kReplaceAllTags:
        boost::replace_all(
            output, make_tag_string(std::get<Pos::kStr1>(op)), std::get<Pos::kStr2>(op));
        break;
      case OpType::kReplaceAll:
        boost::replace_all(output, std::get<Pos::kStr1>(op), std::get<Pos::kStr2>(op));
        break;
      case OpType::kPrependTemplate:
        output.insert(0, getTemplate(std::get<Pos::kStr1>(op)));
        break;
      case OpType::kReplaceTemplate:
        boost::replace_first(output,
                             make_tag_string(std::get<Pos::kStr1>(op)),
                             getTemplate(std::get<Pos::kStr2>(op)));
        break;
      case OpType::kInsertBeforeFunc: {
        const std::string& func_name = std::get<Pos::kStr1>(op);
        auto range = get_function_bounds(output, func_name);
        if (!range.empty()) {
          const auto pos = range.begin() - output.begin();
          output.insert(pos, std::get<Pos::kStr2>(op));
        }
        break;
      }
      case OpType::kReplaceFuncCall: {
        if (rebindMap) {  // spirv path
          // push onto the call rebind map for IR fixup
          rebindMap->insert({std::get<Pos::kStr1>(op),
                             {std::get<Pos::kStr2>(op), std::get<Pos::kRequired>(op)}});
        } else {  // pure GLSL path
          boost::replace_all(output, std::get<Pos::kStr1>(op), std::get<Pos::kStr2>(op));
        }
        break;
      }
      case OpType::kReplaceFuncDef: {
        // TODO(scb): This replaces a function definition with a whole chunk of new code,
        // usually a Scale. For example, getx() and gety() are typically replaced with
        // unique versions of quantitative scale, including UBO and sub functions. This
        // would be much better handled by simply adding these as a separate string that
        // we feed to glslang, leaving the original function in place. We can then simply
        // retarget the function calls to point to the new IntermAggregate node.
        // The tricky part will be dealing with decimal or project wrapped parameters.
        // We'll need to either restructure the shaders slightly, or explore more advanced
        // IR merging.
        const std::string& name = std::get<Pos::kStr1>(op);
        auto range = get_function_bounds(output, name);
        if (!range.empty()) {
          boost::replace_range(output, range, std::get<Pos::kStr2>(op));
        } else if (std::get<Pos::kRequired>(op)) {
          // TODO(scb): Originally this was prefixed by the Mark's string operator output.
          // We need to add some debug information to the builder for these cases.
          RUNTIME_EX_ASSERT(
              false,
              "Cannot find a properly defined \"" + name + "\" function in the shader.");
        }
        break;
      }
    }
  }

  return {output, local_preamble};
}

std::string ShaderManager::buildGlslSubString(const Builder& builder) const {
  // just return the glsl string (no preamble)
  return _processOperators(builder, nullptr).first;
}

std::string ShaderManager::buildGlsl(Builder& builder, bool saveArtifacts) const {
  auto impl = dynamic_cast<BuilderImpl*>(&builder);
  CHECK(impl);
  if (impl->_cache.isValid) {
    return impl->_cache.glsl;
  }

  impl->_clearCache();

  std::string source_base, local_preamble;
  std::tie(source_base, local_preamble) = _processOperators(builder, nullptr);

  // Build final string
  if (impl->_requires & Builder::Requires::kTypeDefinesGLSL) {
    impl->_cache.glsl = stage_to_header_comment(impl->_shaderStage) + glsl_shader_header +
                        _extensionStr + _typeDefinesMacro + local_preamble + source_base;
  } else {
    impl->_cache.glsl = stage_to_header_comment(impl->_shaderStage) + glsl_shader_header +
                        _extensionStr + local_preamble + source_base;
  }

  // uniquify UBO suffices (GLSL only)
  int ubo_suffix = static_cast<int>(builder.getShaderStage()) * 100;
  while (boost::find_first(impl->_cache.glsl, "<uniqueUboSuffix>")) {
    boost::replace_first(
        impl->_cache.glsl, "<uniqueUboSuffix>", std::to_string(ubo_suffix++));
  }

  // Save artifacts if required
  if (_canSaveArtifacts &&
      (saveArtifacts || (_alwaysSaveArtifacts & ShaderArtifactTypeBits::kBuilder) ||
       (Builder::Requires::kSaveArtifacts & impl->_requires))) {
    _serializeBuilder(builder, library_item_to_filename(impl->_libraryItem));
  }

  impl->_cache.isValid = true;
  return impl->_cache.glsl;
}

// For Spirv, we generate a Glsl string and a function call replace map. This
// encapsulates both the kReplaceFuncCall operator and subroutines. These get passed
// to glslang which first parses the GLSL into parse trees. We then traverse those
// replacing function call nodes with their new targets.
spirv_t ShaderManager::buildSpirv(Builder& builder, bool saveArtifacts) const {
  auto impl = dynamic_cast<BuilderImpl*>(&builder);
  CHECK(impl);

  // Return cached spirv if we have it
  if (impl->_cache.isValid) {
    return impl->_cache.spirv;
  }
  impl->_clearCache();

  // Seed a unified function call replacement map to handle both subroutine
  // call rebinding and plain replacement operators. This can all be cleaned up once
  // we commit to Spirv exclusively and ditch the pure GLSL path.
  SubroutineMap func_rebind_map(impl->_subroutineMap.begin(), impl->_subroutineMap.end());

  // Build GLSL string and function bindings
  // TODO(scb): multi-string support in glslangWrapper
  std::string glsl_string, local_preamble;
  std::tie(glsl_string, local_preamble) = _processOperators(builder, &func_rebind_map);

  // Generate spirv
  std::string pretty_name = library_item_to_filename(impl->_libraryItem);
  auto compile_result = _glslangWrapper->glslToSpirv(pretty_name,
                                                     glsl_string,
                                                     spirv_shader_header + local_preamble,
                                                     impl->_entryPoint,
                                                     impl->_shaderStage,
                                                     func_rebind_map);

  spirv_t opt_spirv;

  // Check if the spirv blob is empty
  if (!compile_result.first.empty()) {
    impl->_cache.spirv = std::move(compile_result.first);

    // TODO(scb): formalize spirv-opt pass / reflection
#if USE_SPIRV_OPT
    // TODO(scb): decide if we want to keep both the vanilla and optimized spirv around.
    // For now we only keep one, and just return vanilla vs optimized based on the
    // build flag.
    // Will resolve this with formal support for spirv-opt [BE-2779]
    impl->_cache.spirv = optimize_spirv(impl->_cache.spirv);
#endif
  } else {
    // Write all artifacts on error with debug builds
    saveArtifacts = true;
  }

  // Save artifacts
  if (_canSaveArtifacts) {
    ShaderArtifactTypeBits artifacts_to_save;
    if (saveArtifacts || (Builder::Requires::kSaveArtifacts & impl->_requires)) {
      artifacts_to_save = ShaderArtifactTypeBits::kAll;
    } else {
      artifacts_to_save = _alwaysSaveArtifacts;
    }

    if (artifacts_to_save) {
      auto basename = library_item_to_filename(impl->_libraryItem);
      if (ShaderArtifactTypeBits::kBuilder & artifacts_to_save) {
        _serializeBuilder(builder, basename);
      }

      write_spirv_artifacts(
          glsl_string, impl->_cache.spirv, opt_spirv, basename, artifacts_to_save);
    }
  }

  // Check if the spirv is empty. We do this last so we can save any useful artifacts
  // for debugging first. CompileResult should contain useful error log info, but handle
  // the empty case too.
  RUNTIME_EX_ASSERT(!impl->_cache.spirv.empty(),
                    compile_result.second.empty()
                        ? "Error generating Spir-V for \"" + pretty_name + "\""
                        : compile_result.second);
  impl->_cache.isValid = true;

#if 0
  // print cache size
  std::cout << "Cache size:\n";
  std::cout << "  spirv:    " << (sizeof(uint32_t) * impl->_cache.spirv.size()) << "\n";
  std::cout << "  glsl:     " << impl->_cache.glsl.size() << "\n";
#endif

  return impl->_cache.spirv;
}

ShaderReflection& ShaderManager::getReflection(Builder& builder) const {
  auto impl = dynamic_cast<BuilderImpl*>(&builder);
  CHECK(impl);
  return impl->_cache.reflection;
}

const ShaderReflection& ShaderManager::getReflection(const Builder& builder) const {
  auto impl = dynamic_cast<const BuilderImpl*>(&builder);
  CHECK(impl);
  return impl->_cache.reflection;
}

void ShaderManager::saveArtifacts(const Builder& builder,
                                  const std::string& sub_directory,
                                  ShaderArtifactTypeBits type) const {
  if (_canSaveArtifacts) {
    auto impl = dynamic_cast<const BuilderImpl*>(&builder);
    CHECK(impl);

    auto basename = library_item_to_filename(impl->_libraryItem);

    // Handle sub_directory
    if (!sub_directory.empty()) {
      if (create_artifact_subdir(sub_directory).empty()) {
        return;
      }
      basename = sub_directory + '/' + basename;
    }

    _serializeBuilder(builder, basename);

    write_spirv_artifacts(
        impl->_cache.glsl, impl->_cache.spirv, spirv_t(), basename, type);
  }
}

ShaderManager::BuilderShPtr ShaderManager::createBuilder(
    const std::string& templateName,
    const Builder::Requires requires,
    const std::string& entryPoint) const {
  auto const& lib_item =
      _enableSpirv ? _library->get("Spirv/" + templateName) : _library->get(templateName);
  return std::make_shared<BuilderImpl>(lib_item, requires, entryPoint, _enableSpirv);
}

ShaderManager::BuilderShPtrVector ShaderManager::createBuilderVector(
    const std::vector<Builder::ConstructionArgs>& builderArgs) const {
  BuilderShPtrVector rtn;
  for (const auto& args : builderArgs) {
    rtn.push_back(createBuilder(args.templateName, args.requires, args.entryPoint));
  }
  return rtn;
}

ShaderManager::BuilderShPtr ShaderManager::cloneBuilder(const Builder& src) const {
  const auto src_impl = dynamic_cast<const BuilderImpl*>(&src);
  CHECK(src_impl);
  auto clone = std::make_shared<BuilderImpl>(
      src_impl->_libraryItem, src_impl->_requires, src_impl->_entryPoint, _enableSpirv);
  clone->_opList = src_impl->_opList;
  clone->_subroutineMap = src_impl->_subroutineMap;

  clone->_cache.isValid = src_impl->_cache.isValid;
  clone->_cache.spirv = src_impl->_cache.spirv;
  clone->_cache.glsl = src_impl->_cache.glsl;

  return clone;
}

ShaderManager::BuilderShPtrVector ShaderManager::cloneBuilderVector(
    const BuilderShPtrVector& srcVector) const {
  BuilderShPtrVector rtn;
  for (const auto& src : srcVector) {
    rtn.push_back(std::move(cloneBuilder(*(src.get()))));
  }
  return rtn;
}

SubroutineMap ShaderManager::mergeSubroutineMaps(
    const BuilderShPtrVector& builders) const {
  CHECK(builders.size());
  SubroutineMap merged_map;
  for (const auto& b : builders) {
    const auto& src = b->getSubroutineMap();
    merged_map.insert(src.begin(), src.end());
  }
  return merged_map;
}

//
// Builder Serialization / Deserialization
//
namespace {
using OpType = BuilderImpl::OpType;
static std::unordered_map<std::string, OpType> string_to_operator_map = {
    {"kAddPreamble", OpType::kAddPreamble},
    {"kReplaceFirstTag", OpType::kReplaceFirstTag},
    {"kReplaceAllTags", OpType::kReplaceAllTags},
    {"kReplaceAll", OpType::kReplaceAll},
    {"kPrependTemplate", OpType::kPrependTemplate},
    {"kReplaceTemplate", OpType::kReplaceTemplate},
    {"kInsertBeforeFunc", OpType::kInsertBeforeFunc},
    {"kReplaceFuncCall", OpType::kReplaceFuncCall},
    {"kReplaceFuncDef", OpType::kReplaceFuncDef}};

std::string to_string(const BuilderImpl::OpType op) {
  using OpType = BuilderImpl::OpType;
  switch (op) {
    case OpType::kAddPreamble:
      return "kAddPreamble";
    case OpType::kReplaceFirstTag:
      return "kReplaceFirstTag";
    case OpType::kReplaceAllTags:
      return "kReplaceAllTags";
    case OpType::kReplaceAll:
      return "kReplaceAll";
    case OpType::kPrependTemplate:
      return "kPrependTemplate";
    case OpType::kReplaceTemplate:
      return "kReplaceTemplate";
    case OpType::kInsertBeforeFunc:
      return "kInsertBeforeFunc";
    case OpType::kReplaceFuncCall:
      return "kReplaceFuncCall";
    case OpType::kReplaceFuncDef:
      return "kReplaceFuncDef";
  }
  return "";
}

void validate_builder_json_schema(const rapidjson::Document& document) {
  using namespace rapidjson;

  // Just use statics here to avoid pulling rapidjson into the main header
  static std::unique_ptr<SchemaDocument> schema_doc;
  static std::unique_ptr<SchemaValidator> validator;
  if (!validator) {
    // Prepare schema validator
    Document sd;
    if (sd.Parse(get_shader_builder_schema().c_str()).HasParseError()) {
      LOG(ERROR) << "Invalid schema";
    }
    schema_doc = std::make_unique<SchemaDocument>(sd);
    validator = std::make_unique<SchemaValidator>(*schema_doc);
  } else {
    validator->Reset();
  }

  if (!document.Accept(*validator)) {
    // Invalid according to schema, build error string.
    StringBuffer sb;
    validator->GetInvalidSchemaPointer().StringifyUriFragment(sb);
    std::string err("Schema validation failed: " + std::string(sb.GetString()) +
                    "\nSchema keyword: " + validator->GetInvalidSchemaKeyword());
    sb.Clear();
    validator->GetInvalidDocumentPointer().StringifyUriFragment(sb);
    err += std::string("\nDocument pointer: ") + sb.GetString();
    THROW_RUNTIME_EX(err);
  }
}

}  // namespace

void ShaderManager::_serializeBuilder(const Builder& builder,
                                      const std::string& filename) const {
  if (shader_artifacts_enabled_in_build()) {
    const auto impl = dynamic_cast<const BuilderImpl*>(&builder);
    CHECK(impl);

    if (!_canSaveArtifacts) {
      LOG(WARNING) << "Unable to serialize shader builder, artifact saving unavailable";
      return;
    }

    rapidjson::Document doc;
    doc.SetObject();
    auto& allocator = doc.GetAllocator();

    // Shader template
    std::string name = std::get<Library::ItemPos::kName>(impl->_libraryItem);
    if (_enableSpirv) {
      // trim off the temporary `Spirv/` path prefix [BE-3557]
      name = name.erase(0, 6);
    }
    doc.AddMember("baseTemplate", name, allocator);

    // Entrypoint
    if (!impl->_entryPoint.empty()) {
      doc.AddMember("entryPoint", impl->_entryPoint, allocator);
    }

    // Operators
    if (!impl->_opList.empty()) {
      using Pos = BuilderImpl::OpPos;
      rapidjson::Value op_array(rapidjson::kArrayType);
      for (const auto& op : impl->_opList) {
        rapidjson::Value op_json(rapidjson::kObjectType);
        op_json.AddMember("name", to_string(std::get<Pos::kType>(op)), allocator);
        op_json.AddMember("string1", std::get<Pos::kStr1>(op), allocator);
        op_json.AddMember("string2", std::get<Pos::kStr2>(op), allocator);
        op_json.AddMember("required", std::get<Pos::kRequired>(op), allocator);
        op_array.PushBack(op_json, allocator);
      }
      doc.AddMember("operators", op_array, allocator);
    }

    // Subroutines
    if (!impl->_subroutineMap.empty()) {
      rapidjson::Value sub_array(rapidjson::kArrayType);
      for (const auto& sub : impl->_subroutineMap) {
        rapidjson::Value sub_json(rapidjson::kObjectType);
        sub_json.AddMember("call", sub.first, allocator);
        sub_json.AddMember("target", sub.second.first, allocator);
        sub_json.AddMember("required", sub.second.second, allocator);
        sub_array.PushBack(sub_json, allocator);
      }
      doc.AddMember("subroutines", sub_array, allocator);
    }

    // Sanity check against the schema
    validate_builder_json_schema(doc);

    // convert to a pretty json string
    rapidjson::StringBuffer buffer;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
    writer.SetIndent(' ', 2);
    doc.Accept(writer);

    // write to file
    std::string fullpath(_artifactPath + filename + ".builder");
    std::fstream file(fullpath, std::fstream::out);
    if (!file) {
      LOG(WARNING) << "Failed to open builder serialization file \'" + fullpath + "\'.";
      return;
    }

    file << buffer.GetString();
  }
}

ShaderManager::BuilderShPtr ShaderManager::deserializeBuilder(
    const std::string& jsonString) {
  using namespace rapidjson;

  // Initial parsing
  Document doc;
  if (doc.Parse(jsonString.c_str()).HasParseError()) {
    // Not a valid JSON
    std::string err(GetParseError_En(doc.GetParseError()));
    THROW_RUNTIME_EX("Error parsing builder serialization file: " + err);
  }

  validate_builder_json_schema(doc);

  Value& template_name = doc["baseTemplate"];
  std::string entry_point;
  if (doc.HasMember("entryPoint")) {
    entry_point = doc["entryPoint"].GetString();
  }

  auto builder =
      createBuilder(template_name.GetString(), Builder::Requires::kNothing, entry_point);
  CHECK(builder);

  if (doc.HasMember("operators")) {
    Value& operators = doc["operators"];
    if (operators.IsArray()) {
      for (auto& op : operators.GetArray()) {
        Value& val_name = op["name"];
        Value& val_str1 = op["string1"];
        Value& val_str2 = op["string2"];
        Value& val_req = op["required"];

        auto op_itr = string_to_operator_map.find(val_name.GetString());
        CHECK(op_itr != string_to_operator_map.end());

        std::string str1 = val_str1.GetString();
        std::string str2 = val_str2.GetString();
        bool req = val_req.GetBool();

        switch (op_itr->second) {
          case OpType::kAddPreamble:
            builder->addPreambleString(str1);
            break;
          case OpType::kReplaceFirstTag:
            builder->replaceFirstTag(str1, str2);
            break;
          case OpType::kReplaceAllTags:
            builder->replaceAllTags(str1, str2);
            break;
          case OpType::kReplaceAll:
            builder->replaceAll(str1, str2);
            break;
          case OpType::kPrependTemplate:
            builder->prependTemplate(str1);
            break;
          case OpType::kReplaceTemplate:
            builder->replaceTagWithTemplate(str1, str2);
            break;
          case OpType::kInsertBeforeFunc:
            builder->insertBeforeFunction(str1, str2);
            break;
          case OpType::kReplaceFuncCall:
            builder->replaceFunctionCall(str1, str2);
            break;
          case OpType::kReplaceFuncDef:
            builder->replaceFunctionDefinition(str1, str2, req);
            break;
        }
      }
    }
  }

  if (doc.HasMember("subroutines")) {
    Value& subroutines = doc["subroutines"];
    if (subroutines.IsArray()) {
      for (auto& sr : subroutines.GetArray()) {
        Value& val_call = sr["call"];
        Value& val_targ = sr["target"];
        Value& val_req = sr["required"];

        builder->addSubroutineBinding(
            val_call.GetString(), val_targ.GetString(), val_req.GetBool());
      }
    }
  }

  return builder;
}

}  // namespace GfxDriver
