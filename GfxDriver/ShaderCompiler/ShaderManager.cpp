#include "ShaderManager.h"
#include "../RenderError.h"
#include "Library.h"

// Spirv tools
#include <SPIRV/GlslangToSpv.h>
#include <SPIRV/disassemble.h>
#include <glslang/Public/ShaderLang.h>
#include <spirv-tools/libspirv.h>
#include "GlslangWrapper.h"

#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>

#include <regex>
#include <utility>

// path management for artifacts
// TODO(scb) std::filesystem all the things
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>

// WIP spirv-opt support
#define USE_SPIRV_OPT 0

#if USE_SPIRV_OPT
#include <spirv-tools/optimizer.hpp>
#endif

namespace GfxDriver {

namespace {

std::string to_extension(ShaderStage stage) {
  switch (stage) {
    case ShaderStage::kVertex:
      return std::string("vert");
    case ShaderStage::kFragment:
      return std::string("frag");
    case ShaderStage::kGeometry:
      return std::string("geom");
    case ShaderStage::kTessControl:
      return std::string("tesc");
    case ShaderStage::kTessEval:
      return std::string("tese");
    case ShaderStage::kCompute:
      return std::string("comp");
  }
  return std::string();
}

std::string stage_to_header_comment(ShaderStage stage) {
  switch (stage) {
    case ShaderStage::kVertex:
      return std::string("// VERTEX SHADER\n");
    case ShaderStage::kFragment:
      return std::string("// FRAGMENT SHADER\n");
    case ShaderStage::kGeometry:
      return std::string("// GEOMETRY SHADER\n");
    case ShaderStage::kTessControl:
      return std::string("// TESS CONTROL SHADER\n");
    case ShaderStage::kTessEval:
      return std::string("// TESS EVALUATION SHADER\n");
    case ShaderStage::kCompute:
      return std::string("// COMPUTE SHADER\n");
  }
  return std::string();
}

std::string template_name_to_fname(const std::string& templateName, ShaderStage stage) {
  // strip internal path from base template name
  std::size_t pos = templateName.find_last_of("/");
  std::string basename =
      pos != std::string::npos ? templateName.substr(pos + 1) : templateName;
  // pop off any extension and add one based on shader stage. These are likely
  // identical but some have ".glsl" which isn't helpful
  return basename.substr(0, basename.find_first_of(".")) + "." + to_extension(stage);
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

void write_spirv_artifacts(const std::string& glslString,
                           const spirv_t& spv,
                           const spirv_t& opt_spv,
                           const std::string& baseName,
                           bool writeGlslString,
                           bool writeBinary,
                           bool writeDisassembly) {
  struct passwd* pw = getpwuid(getuid());
  std::string home_dir(pw->pw_dir);

  if (writeGlslString) {
    std::string glsl_filename(home_dir + "/temp/" + baseName + ".glsl");
    std::fstream file;
    file.open(glsl_filename, std::fstream::out);
    if (file.is_open()) {
      file << glslString;
      file.close();
    } else {
      LOG(WARNING) << "Failed to open builder serialization file \'" + glsl_filename +
                          "\'.";
    }
  }

  if (spv.size() > 0) {
    if (writeBinary) {
      // unoptimized spirv
      std::string binary_filename(home_dir + "/temp/" + baseName + ".spv");
      glslang::OutputSpvBin(spv, binary_filename.c_str());

      // optimized spirv
#if USE_SPIRV_OPT
      std::string opt_filename(home_dir + "/temp/" + baseName + ".opt.spv");
      glslang::OutputSpvBin(opt_spv, binary_filename.c_str());
#endif
    }
    if (writeDisassembly) {
      // TODO(scb): write optimized spirv disassembly as well?
      std::string disassembly_filename(home_dir + "/temp/" + baseName + ".spvdis.txt");
      std::fstream file;
      file.open(disassembly_filename, std::fstream::out);
      if (file.is_open()) {
        spv::Disassemble(file, spv);
        file.close();
      } else {
        LOG(WARNING) << "Failed to open file \'" << disassembly_filename
                     << "\' while attempting to write spir-v disassembly.";
      }
    }
  }
}

}  // namespace

namespace {
//
// Builder implementation (internal / private)
//
// TODO(scb): make Builder concrete and pimpl this to isolate the inteface
class BuilderImpl : public ShaderManager::Builder {
 public:
  explicit BuilderImpl(const std::string& baseTemplateName,
                       const ShaderStage stage,
                       Requires req,
                       const std::string& entryPoint,
                       const bool enableSpirv);
  explicit BuilderImpl(const ConstructionArgs& args, const bool enableSpirv);

  ~BuilderImpl() override;

  // from Builder
  bool isSpirvEnabled() const final;

  ShaderStage getShaderStage() const final;
  const std::string& getEntryPoint() const final;

  std::string makeTag(const std::string& name) const final;

  void addPreambleString(std::string str) final;

  void replaceAll(std::string searchStr, std::string newStr) final;

  void replaceFirstTag(const std::string& tagStr, std::string newStr) final;
  void replaceAllTags(const std::string& tagStr, std::string newStr) final;
  void addTemplate(std::string templateName) final;
  void replaceTagWithTemplate(const std::string& tagStr, std::string templateName) final;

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
  std::string _baseTemplateName;
  ShaderStage _shaderStage;
  Requires _requires;
  std::string _entryPoint;

  // Added for ProjectionShader updating. DO NOT USE
  bool _enableSpirv;

  enum class OpType {
    kAddPreamble,
    kReplaceFirst,
    kReplaceAll,
    kAddTemplate,
    kReplaceTemplate,
    kInsertBeforeFunc,
    kReplaceFuncCall,
    kReplaceFuncDef
  };

  enum OpPos { kType, kStr1, kStr2, kRequired };

  using Operator = std::tuple<OpType, std::string, std::string, bool>;

  // Simple cache
  // TODO(scb) I forsee needing the cache to be detachable from the Builder
  // as both grow more complex. The cache itself should remain opaque outside
  // the compiler infrastructure. For now keeping it tucked away here works fine
  struct Cache {
    spirv_t spirv;
    std::string glsl;
    bool isValid;
    Cache() : isValid(false) {}
  };

  void _addOperator(OpType type,
                    std::string str1 = std::string(),
                    std::string str2 = std::string(),
                    bool isRequired = false);
  void _clearCache();

  std::vector<Operator> _opList;
  SubroutineMap _subroutineMap;
  Cache _cache;

  friend class ::GfxDriver::ShaderManager;
  friend std::string to_string(const BuilderImpl::OpType);
  friend void serialize_builder(const BuilderImpl&, const std::string& filename);
};

constexpr char tag_open = '<';
constexpr char tag_close = '>';

BuilderImpl::BuilderImpl(const std::string& baseTemplateName,
                         ShaderStage stage,
                         Requires requires,
                         const std::string& entryPoint,
                         const bool enableSpirv)
    : _baseTemplateName(baseTemplateName)
    , _shaderStage(stage)
    , _requires(requires)
    , _entryPoint(entryPoint)
    , _enableSpirv(enableSpirv) {}

BuilderImpl::BuilderImpl(const ConstructionArgs& args, const bool enableSpirv)
    : _baseTemplateName(args.templateName)
    , _shaderStage(args.stage)
    , _requires(args.requires)
    , _entryPoint(args.entryPoint)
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
  return std::string(tag_open + name + tag_close);
}

void BuilderImpl::addPreambleString(std::string str) {
  _addOperator(OpType::kAddPreamble, std::move(str));
}

void BuilderImpl::replaceAll(std::string searchStr, std::string newStr) {
  _addOperator(OpType::kReplaceAll, std::move(searchStr), std::move(newStr));
}

void BuilderImpl::replaceFirstTag(const std::string& tagStr, std::string newStr) {
  _addOperator(OpType::kReplaceFirst, tag_open + tagStr + tag_close, std::move(newStr));
}

void BuilderImpl::replaceAllTags(const std::string& tagStr, std::string newStr) {
  _addOperator(OpType::kReplaceAll, tag_open + tagStr + tag_close, std::move(newStr));
}

void BuilderImpl::addTemplate(std::string nameStr) {
  _addOperator(OpType::kAddTemplate, std::move(nameStr));
}

void BuilderImpl::replaceTagWithTemplate(const std::string& tagStr,
                                         std::string templateName) {
  _addOperator(
      OpType::kReplaceTemplate, tag_open + tagStr + tag_close, std::move(templateName));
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

// TODO: string_view all the things
constexpr char spirv_shader_header[] = R"(#version 450 core
#extension GL_EXT_shader_explicit_arithmetic_types : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_ARB_gpu_shader_int64 : require
)";

// TODO: string_view
static std::string glsl_shader_header("#version 450 core\n");
}  // namespace

//
// ShaderManager
//

ShaderManager::ShaderManager(LibraryUqPtr library, bool enableSpirv)
    : _library(std::move(library)), _enableSpirv(enableSpirv) {
  CHECK(_library);
  _glslangWrapper = std::make_unique<GlslangWrapper>(*_library);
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
  _library->add("Marks/typeDefines.glsl", _typeDefinesMacro);
}

const std::string& ShaderManager::getTemplate(const std::string& internalPath) const {
  CHECK(_library);
  return _library->get(internalPath);
}

std::pair<std::string, std::string> ShaderManager::_processOperators(
    const Builder& builder,
    SubroutineMap* rebindMap) const {
  const auto impl = dynamic_cast<const BuilderImpl*>(&builder);
  CHECK(impl);

  std::string output = _enableSpirv ? _library->get("Spirv/" + impl->_baseTemplateName)
                                    : _library->get(impl->_baseTemplateName);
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
      case OpType::kReplaceFirst:
        boost::replace_first(output, std::get<Pos::kStr1>(op), std::get<Pos::kStr2>(op));
        break;
      case OpType::kReplaceAll:
        boost::replace_all(output, std::get<Pos::kStr1>(op), std::get<Pos::kStr2>(op));
        break;
      case OpType::kAddTemplate:
        output.append(getTemplate(std::get<Pos::kStr1>(op)));
        break;
      case OpType::kReplaceTemplate:
        boost::replace_first(
            output, std::get<Pos::kStr1>(op), getTemplate(std::get<Pos::kStr2>(op)));
        break;
      case OpType::kInsertBeforeFunc: {
        const std::string& func_name = std::get<Pos::kStr1>(op);
        auto range = get_function_bounds(output, func_name);
        if (!range.empty()) {
          const auto pos = range.begin() - output.begin();
          output.insert(pos, std::get<Pos::kStr2>(op));
        }
      } break;
      case OpType::kReplaceFuncCall: {
        if (rebindMap) {  // spirv path
          // push onto the call rebind map for IR fixup
          rebindMap->insert({std::get<Pos::kStr1>(op),
                             {std::get<Pos::kStr2>(op), std::get<Pos::kRequired>(op)}});
        } else {  // pure GLSL path
          boost::replace_all(output, std::get<Pos::kStr1>(op), std::get<Pos::kStr2>(op));
        }
      } break;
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
      } break;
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

  // Save artifacts if required
  if (saveArtifacts || (impl->_requires & Builder::Requires::kSaveArtifacts)) {
    _serializeBuilder(
        builder, template_name_to_fname(impl->_baseTemplateName, impl->_shaderStage));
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
  impl->_cache.spirv = _glslangWrapper->glslToSpirv(glsl_string,
                                                    spirv_shader_header + local_preamble,
                                                    impl->_entryPoint,
                                                    impl->_shaderStage,
                                                    func_rebind_map,
                                                    true);

  // TODO(scb): formalize spirv-opt pass / reflection
  // TODO(scb): integrate spirv-cross libraries
  spirv_t opt_spirv;
#if USE_SPIRV_OPT
  // TODO(scb): decide if we want to keep both the vanilla and optimized spirv around.
  // For now we only keep one, and just return vanilla vs optimized based on the
  // build flag.
  // Will resolve this with formal support for spirv-opt [BE-2779]
  if (!impl->_cache.spirv.empty()) {
    impl->_cache.spirv = optimize_spirv(spirv);
  }
#endif

  // TODO(scb): properly integrate file saving for internal usage
  // We need to be able to construct meaningful filenames, so one option
  // is to attach metadata to the builders at creation time. This would also
  // be useful for attaching names to the compiled shader resources which
  // will make them easier to work with in the graphics debugger. For now
  // just base it off the template name
  if (saveArtifacts || (impl->_requires & Builder::Requires::kSaveArtifacts)) {
    std::string basename =
        template_name_to_fname(impl->_baseTemplateName, impl->_shaderStage);
    _serializeBuilder(builder, basename);
    write_spirv_artifacts(
        glsl_string, impl->_cache.spirv, spirv_t(), basename, true, true, true);
  }

  // Check if the spirv is empty. We do this last so we can save any useful artifacts
  // for debugging first
  RUNTIME_EX_ASSERT(!impl->_cache.spirv.empty(), "Error generating Spir-V");
  impl->_cache.isValid = true;

  return impl->_cache.spirv;
}

ShaderManager::BuilderShPtr ShaderManager::createBuilder(
    const std::string& templateName,
    ShaderStage stage,
    const Builder::Requires requires,
    const std::string& entryPoint) const {
  return std::make_shared<BuilderImpl>(
      templateName, stage, requires, entryPoint, _enableSpirv);
}

ShaderManager::SharedBuilderVector ShaderManager::createSharedBuilderVector(
    const std::vector<Builder::ConstructionArgs>& builderArgs) const {
  std::vector<BuilderShPtr> rtn;
  for (const auto& args : builderArgs) {
    rtn.push_back(std::make_shared<BuilderImpl>(args, _enableSpirv));
  }
  return rtn;
}

ShaderManager::BuilderShPtr ShaderManager::cloneBuilder(const Builder& src) const {
  const auto src_impl = dynamic_cast<const BuilderImpl*>(&src);
  CHECK(src_impl);
  auto clone = std::make_shared<BuilderImpl>(src_impl->_baseTemplateName,
                                             src_impl->_shaderStage,
                                             src_impl->_requires,
                                             src_impl->_entryPoint,
                                             _enableSpirv);
  clone->_opList = src_impl->_opList;
  clone->_subroutineMap = src_impl->_subroutineMap;

  clone->_cache.isValid = src_impl->_cache.isValid;
  clone->_cache.spirv = src_impl->_cache.spirv;
  clone->_cache.glsl = src_impl->_cache.glsl;

  return clone;
}

ShaderManager::SharedBuilderVector ShaderManager::cloneSharedBuilderVector(
    const SharedBuilderVector& srcVector) const {
  SharedBuilderVector rtn;
  for (const auto& src : srcVector) {
    rtn.push_back(std::move(cloneBuilder(*(src.get()))));
  }
  return rtn;
}

SubroutineMap ShaderManager::mergeSubroutineMaps(
    const SharedBuilderVector& builders) const {
  CHECK(builders.size());
  SubroutineMap merged_map;
  for (const auto& b : builders) {
    const auto& src = b->getSubroutineMap();
    merged_map.insert(src.begin(), src.end());
  }
  return merged_map;
}

namespace {
std::string to_string(const BuilderImpl::OpType op) {
  using OpType = BuilderImpl::OpType;
  switch (op) {
    case OpType::kAddPreamble:
      return std::string("kAddPreamble");
    case OpType::kReplaceFirst:
      return std::string("kReplaceFirst");
    case OpType::kReplaceAll:
      return std::string("kReplaceAll");
    case OpType::kAddTemplate:
      return std::string("kAddTemplate");
    case OpType::kReplaceTemplate:
      return std::string("kReplaceTemplate");
    case OpType::kInsertBeforeFunc:
      return std::string("kInsertBeforeFunc");
    case OpType::kReplaceFuncCall:
      return std::string("kReplaceFuncCall");
    case OpType::kReplaceFuncDef:
      return std::string("kReplaceFuncDef");
  }
  return std::string();
}
}  // namespace

void ShaderManager::_serializeBuilder(const Builder& builder,
                                      const std::string& filename) const {
  const auto impl = dynamic_cast<const BuilderImpl*>(&builder);
  CHECK(impl);

  struct passwd* pw = getpwuid(getuid());
  std::string fullpath(std::string(pw->pw_dir) + "/temp/" + filename + ".builder");
  std::fstream file;
  file.open(fullpath, std::fstream::out);
  if (!file.is_open()) {
    LOG(WARNING) << "Failed to open builder serialization file \'" + fullpath + "\'.";
    return;
  }

  // Simple JSON serialization
  file << "{\n";
  file << "  \"baseTemplate\": \"" << impl->_baseTemplateName << "\",\n";
  file << "  \"operators\": [\n";
  bool is_first = true;
  for (const auto& op : impl->_opList) {
    if (!is_first) {
      file << ",\n";
    }
    is_first = false;
    file << "    {\n";
    file << "      \"name\": \"" << to_string(std::get<0>(op)) << "\",\n";
    file << "      \"string1\": \"" << std::get<1>(op) << "\",\n";
    file << "      \"string2\": \"" << std::get<2>(op) << "\",\n";
    file << "      \"required\": \"" << std::to_string(std::get<3>(op)) << "\"\n";
    file << "    }";
  }
  file << "\n  ],\n";
  file << "  \"subroutines\": [\n";
  is_first = true;
  for (const auto& sub : impl->_subroutineMap) {
    if (!is_first) {
      file << ",\n";
    }
    is_first = false;
    file << "    {\n";
    file << "      \"call\": \"" << sub.first << "\",\n";
    file << "      \"target\": \"" << sub.second.first << "\",\n";
    file << "      \"required\": \"" << std::to_string(sub.second.second) << "\"\n";
    file << "    }";
  }
  file << "\n  ]\n";
  file << "}\n";

  file.close();
}

}  // namespace GfxDriver
