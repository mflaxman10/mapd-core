#include "GfxDriver/ShaderCompiler/ShaderManager.h"

// path management for builder serialization
// TODO(scb) std::filesystem all the things
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>

#include <fstream>
#include <functional>
#include <iomanip>
#include <regex>
#include <utility>

// string manipulation
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>

#include <rapidjson/document.h>
#include <rapidjson/error/en.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/schema.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "GfxDriver/RenderError.h"
#include "GfxDriver/ShaderCompiler/GlslangWrapper.h"
#include "GfxDriver/ShaderCompiler/JSONSchemas.h"
#include "GfxDriver/ShaderCompiler/Library.h"
#include "GfxDriver/ShaderCompiler/ShaderReflection.h"
#include "GfxDriver/ShaderCompiler/SpirvArtifacts.h"

// WIP spirv-opt support
#define USE_SPIRV_OPT 0

#if USE_SPIRV_OPT
#include <spirv-tools/optimizer.hpp>
#endif

namespace gfx {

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
    bool is_valid = false;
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

  explicit BuilderImpl(const Library::Item& library_item,
                       Requires req,
                       const std::string& entry_point);

  ~BuilderImpl() override;

  ShaderStage getShaderStage() const final;
  const std::string& getEntryPoint() const final;

  // makeTag will be deprecated. Do not add it to anything new!
  std::string makeTag(const std::string& name) const final;

  void addPreambleString(std::string str) final;

  void replaceAll(std::string search_str, std::string new_str) final;

  void replaceFirstTag(std::string tag_str, std::string new_str) final;
  void replaceAllTags(std::string tag_str, std::string new_str) final;
  void prependTemplate(std::string template_name) final;
  void replaceTagWithTemplate(std::string tag_str, std::string template_name) final;

  void setAttributeType(const std::string& name, bool is_uniform) final;
  void setPropertyInOutTypes(const std::string& prop_name,
                             const BaseTypeGLSL& in_type,
                             const BaseTypeGLSL& out_type) final;

  void insertBeforeFunction(std::string search_str, std::string new_str) final;
  void replaceFunctionCall(std::string orig_sig, std::string new_sig) final;
  void replaceFunctionDefinition(std::string func_name,
                                 std::string new_body,
                                 bool is_required) final;
  void addSubroutineBinding(std::string call, std::string target, bool is_required) final;

 private:
  // Be sure to update ShaderManager::clone() when adding stashes here
  const Library::Item library_item_;
  ShaderStage shader_stage_;
  Requires requires_;
  std::string entry_point_;

  enum OpPos { kType, kStr1, kStr2, kRequired };

  using Operator = std::tuple<OpType, std::string, std::string, bool>;

  void addOperator(OpType type,
                   std::string str1 = std::string(),
                   std::string str2 = std::string(),
                   bool is_required = false);
  void clearCache();

  std::vector<Operator> op_list_;
  SubroutineMap subroutine_map_;
  Cache cache_;

  friend class ::gfx::ShaderManager;
};

constexpr char tag_open = '<';
constexpr char tag_close = '>';
std::string make_tag_string(const std::string& tag_base) {
  return std::string(tag_open + tag_base + tag_close);
}

BuilderImpl::BuilderImpl(const Library::Item& lib_item,
                         Requires requires,
                         const std::string& entry_point)
    : library_item_(lib_item)
    , shader_stage_(
          template_type_to_shader_stage(std::get<Library::ItemPos::kType>(lib_item)))
    , requires_(requires)
    , entry_point_(entry_point) {}

BuilderImpl::~BuilderImpl() {}

void BuilderImpl::addOperator(OpType type,
                              std::string str1,
                              std::string str2,
                              bool is_required) {
  // reset the cache
  cache_.is_valid = false;
  // TODO(is_required to std::optional)
  op_list_.emplace_back(type, std::move(str1), std::move(str2), is_required);
}

void BuilderImpl::clearCache() {
  cache_.is_valid = false;
  cache_.glsl.clear();
  cache_.glsl.shrink_to_fit();
  cache_.spirv.resize(0);
  cache_.spirv.shrink_to_fit();
}

ShaderStage BuilderImpl::getShaderStage() const {
  return shader_stage_;
}

const std::string& BuilderImpl::getEntryPoint() const {
  return entry_point_;
}

std::string BuilderImpl::makeTag(const std::string& name) const {
  return make_tag_string(name);
}

void BuilderImpl::addPreambleString(std::string str) {
  addOperator(OpType::kAddPreamble, std::move(str));
}

void BuilderImpl::replaceAll(std::string search_str, std::string new_str) {
  addOperator(OpType::kReplaceAll, std::move(search_str), std::move(new_str));
}

void BuilderImpl::replaceFirstTag(std::string tag_str, std::string new_str) {
  addOperator(OpType::kReplaceFirstTag, std::move(tag_str), std::move(new_str));
}

void BuilderImpl::replaceAllTags(std::string tag_str, std::string new_str) {
  addOperator(OpType::kReplaceAllTags, std::move(tag_str), std::move(new_str));
}

void BuilderImpl::prependTemplate(std::string name_str) {
  addOperator(OpType::kPrependTemplate, std::move(name_str));
}

void BuilderImpl::replaceTagWithTemplate(std::string tag_str, std::string template_name) {
  addOperator(OpType::kReplaceTemplate, std::move(tag_str), std::move(template_name));
}

void BuilderImpl::setAttributeType(const std::string& name, bool is_uniform) {
  replaceFirstTag(std::string("useU") + name, (is_uniform ? "1" : "0"));
}

void BuilderImpl::setPropertyInOutTypes(const std::string& prop_name,
                                        const ::gfx::BaseTypeGLSL& in_type,
                                        const ::gfx::BaseTypeGLSL& out_type) {
  std::string in_name("inT" + prop_name);
  replaceFirstTag(in_name + "Type", in_type.declString());
  replaceFirstTag(in_name + "Enum", in_type.enumString());

  std::string out_name = ("outT" + prop_name);
  replaceFirstTag(out_name + "Type", out_type.declString());
  replaceFirstTag(out_name + "Enum", out_type.enumString());
}

void BuilderImpl::insertBeforeFunction(std::string search_str, std::string new_str) {
  addOperator(OpType::kInsertBeforeFunc, std::move(search_str), std::move(new_str));
}

void BuilderImpl::replaceFunctionCall(std::string orig_sig, std::string new_sig) {
  addOperator(OpType::kReplaceFuncCall, std::move(orig_sig), std::move(new_sig));
}

void BuilderImpl::replaceFunctionDefinition(std::string name,
                                            std::string body,
                                            bool is_required) {
  addOperator(OpType::kReplaceFuncDef, std::move(name), std::move(body), is_required);
}

void BuilderImpl::addSubroutineBinding(std::string call,
                                       std::string target,
                                       bool is_required) {
  cache_.is_valid = false;
  subroutine_map_[call] = {target, is_required};
}

using str_itr = std::string::iterator;
using str_itr_range = boost::iterator_range<str_itr>;

str_itr_range get_function_bounds(std::string& code_str, const std::string& func_name) {
  std::string regex_str = R"(\h*\w+\h+)" + func_name + R"(\h*\([\w\h\v,]*\)\h*\v*\{)";
  boost::regex func_signature_regex(regex_str);

  auto signature_range = boost::find_regex(code_str, func_signature_regex);

  if (signature_range.empty()) {
    return signature_range;
  }

  auto last_itr = signature_range.end();
  std::vector<str_itr> scope_stack = {last_itr - 1};

  size_t curr_pos = signature_range.end() - code_str.begin();
  while ((curr_pos = code_str.find_first_of("{}", curr_pos)) != std::string::npos) {
    if (code_str[curr_pos] == '{') {
      scope_stack.push_back(code_str.begin() + curr_pos);
    } else {
      // found a '}'
      scope_stack.pop_back();
      if (scope_stack.empty()) {
        last_itr = code_str.begin() + curr_pos + 1;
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
constexpr char spirv_shader_header[] = R"(
#version 450 core
#extension GL_EXT_shader_explicit_arithmetic_types : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_ARB_gpu_shader_int64 : require
)";

constexpr char type_defines_string[] = R"(
#define BOOL 35670
#define BOOL_VEC2 35671
#define BOOL_VEC3 35672
#define BOOL_VEC4 35673
#define INT 5124
#define INT_VEC2 35667
#define INT_VEC3 35668
#define INT_VEC4 35669
#define FLOAT 5126
#define FLOAT_VEC2 35664
#define FLOAT_VEC3 35665
#define FLOAT_VEC4 35666
#define DOUBLE 5130
#define DOUBLE_VEC2 36860
#define DOUBLE_VEC3 36861
#define DOUBLE_VEC4 36862
#define UNSIGNED_INT 5125
#define UNSIGNED_INT_VEC2 36294
#define UNSIGNED_INT_VEC3 36295
#define UNSIGNED_INT_VEC4 36296
#define UNSIGNED_INT64_ARB 5135
#define UNSIGNED_INT64_VEC2_ARB 36853
#define UNSIGNED_INT64_VEC3_ARB 36854
#define UNSIGNED_INT64_VEC4_ARB 36855
#define INT64_ARB 5134
#define INT64_VEC2_ARB 36841
#define INT64_VEC3_ARB 36842
#define INT64_VEC4_ARB 36843
)";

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
ShaderManager::ShaderManager(LibraryUqPtr library)
    : library_(std::move(library))
    , can_save_artifacts_(false)
    , always_save_artifacts_(ShaderArtifactTypeBits::kNone) {
  CHECK(library_);
  glslang_wrapper_ = std::make_unique<GlslangWrapper>(*library_);
  library_->add("Marks/typeDefines.glsl", "glsl", "glsl", type_defines_string);

  if ((can_save_artifacts_ = shader_artifacts_enabled_in_build()) == true) {
    artifact_path_ = get_artifact_pathname();
    can_save_artifacts_ = !artifact_path_.empty();
    LOG_IF(INFO, can_save_artifacts_)
        << "Shader artifact path: \"" << artifact_path_ << "\"";

    // sanity check artifact setup
    always_save_artifacts_ = is_always_save_artifacts_enabled();
    if (always_save_artifacts_ != ShaderArtifactTypeBits::kNone) {
      LOG(INFO) << "Always save shader artifacts enabled";
      if (!can_save_artifacts_) {
        LOG(WARNING) << "Artifact path is invalid or empty!!!";
        always_save_artifacts_ = ShaderArtifactTypeBits::kNone;
      }
    }
  }
}

ShaderManager::~ShaderManager() {
  glslang_wrapper_ = nullptr;
  library_ = nullptr;
}

void ShaderManager::init(std::string_view extension_str) {
  extension_str_ = extension_str;
}

const std::string& ShaderManager::getTemplate(const std::string& internal_path) const {
  CHECK(library_);
  return std::get<Library::ItemPos::kCode>(library_->get(internal_path));
}

ShaderManager::ProcessResult ShaderManager::processOperators(
    const Builder& builder,
    SubroutineMap* rebind_map) const {
  const auto impl = dynamic_cast<const BuilderImpl*>(&builder);
  CHECK(impl);

  std::string output = std::get<Library::ItemPos::kCode>(impl->library_item_);
  CHECK(!output.empty());

  std::string local_preamble;
  using OpType = BuilderImpl::OpType;
  using Pos = BuilderImpl::OpPos;

  for (const auto& op : impl->op_list_) {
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
        if (rebind_map) {  // generating spir-v
          // push onto the call rebind map for IR fixup
          rebind_map->insert({std::get<Pos::kStr1>(op),
                              {std::get<Pos::kStr2>(op), std::get<Pos::kRequired>(op)}});
        } else {  // building substring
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
  return processOperators(builder, nullptr).first;
}
// For Spirv, we generate a Glsl string and a function call replace map. This
// encapsulates both the kReplaceFuncCall operator and subroutines. These get passed
// to glslang which first parses the GLSL into parse trees. We then traverse those
// replacing function call nodes with their new targets.
spirv_t ShaderManager::buildSpirv(Builder& builder,
                                  bool use_vulkan_rules,
                                  bool save_artifacts) const {
  auto impl = dynamic_cast<BuilderImpl*>(&builder);
  CHECK(impl);

  // Return cached spirv if we have it
  if (impl->cache_.is_valid) {
    return impl->cache_.spirv;
  }
  impl->clearCache();

  // Seed a unified function call replacement map to handle both subroutine
  // call rebinding and plain replacement operators. This can all be cleaned up once
  // we commit to Spirv exclusively and ditch the pure GLSL path.
  SubroutineMap func_rebind_map(impl->subroutine_map_.begin(),
                                impl->subroutine_map_.end());

  // Build GLSL string and function bindings
  // TODO(scb): multi-string support in glslangWrapper
  std::string local_preamble;
  std::tie(impl->cache_.glsl, local_preamble) =
      processOperators(builder, &func_rebind_map);

  // Generate spirv
  std::string pretty_name = library_item_to_filename(impl->library_item_);
  auto compile_result =
      glslang_wrapper_->glslToSpirv(pretty_name,
                                    impl->cache_.glsl,
                                    spirv_shader_header + local_preamble,
                                    impl->entry_point_,
                                    impl->shader_stage_,
                                    func_rebind_map,
                                    use_vulkan_rules);

  spirv_t opt_spirv;

  // Check if the spirv blob is empty
  if (!compile_result.first.empty()) {
    impl->cache_.spirv = std::move(compile_result.first);

    // TODO(scb): formalize spirv-opt pass / reflection
#if USE_SPIRV_OPT
    // TODO(scb): decide if we want to keep both the vanilla and optimized spirv around.
    // For now we only keep one, and just return vanilla vs optimized based on the
    // build flag.
    // Will resolve this with formal support for spirv-opt [BE-2779]
    impl->cache_.spirv = optimize_spirv(impl->cache_.spirv);
#endif
  } else {
    // Write all artifacts on error with debug builds
    save_artifacts = true;
  }

  // Save artifacts
  if (can_save_artifacts_) {
    ShaderArtifactTypeBits artifacts_to_save;
    if (save_artifacts || (Builder::Requires::kSaveArtifacts & impl->requires_)) {
      artifacts_to_save = ShaderArtifactTypeBits::kAll;
    } else {
      artifacts_to_save = always_save_artifacts_;
    }

    if (artifacts_to_save) {
      auto basename = library_item_to_filename(impl->library_item_);
      if (ShaderArtifactTypeBits::kBuilder & artifacts_to_save) {
        serializeBuilder(builder, basename);
      }

      write_spirv_artifacts(
          impl->cache_.glsl, impl->cache_.spirv, opt_spirv, basename, artifacts_to_save);
    }
  }

  // Check if the spirv is empty. We do this last so we can save any useful artifacts
  // for debugging first. CompileResult should contain useful error log info, but handle
  // the empty case too.
  RUNTIME_EX_ASSERT(!impl->cache_.spirv.empty(),
                    compile_result.second.empty()
                        ? "Error generating Spir-V for \"" + pretty_name + "\""
                        : compile_result.second);
  impl->cache_.is_valid = true;

#if 0
  // print cache size
  std::cout << "Cache size:\n";
  std::cout << "  spirv:    " << (sizeof(uint32_t) * impl->cache_.spirv.size()) << "\n";
  std::cout << "  glsl:     " << impl->cache_.glsl.size() << "\n";
#endif

  return impl->cache_.spirv;
}

ShaderReflection& ShaderManager::getReflection(Builder& builder) const {
  auto impl = dynamic_cast<BuilderImpl*>(&builder);
  CHECK(impl);
  return impl->cache_.reflection;
}

const ShaderReflection& ShaderManager::getReflection(const Builder& builder) const {
  auto impl = dynamic_cast<const BuilderImpl*>(&builder);
  CHECK(impl);
  return impl->cache_.reflection;
}

void ShaderManager::saveArtifacts(const Builder& builder,
                                  const std::string& sub_directory,
                                  ShaderArtifactTypeBits type) const {
  if (can_save_artifacts_) {
    auto impl = dynamic_cast<const BuilderImpl*>(&builder);
    CHECK(impl);

    auto basename = library_item_to_filename(impl->library_item_);

    // Handle sub_directory
    if (!sub_directory.empty()) {
      if (create_artifact_subdir(sub_directory).empty()) {
        return;
      }
      basename = sub_directory + '/' + basename;
    }

    serializeBuilder(builder, basename);

    write_spirv_artifacts(
        impl->cache_.glsl, impl->cache_.spirv, spirv_t(), basename, type);
  }
}

ShaderManager::BuilderShPtr ShaderManager::createBuilder(
    const std::string& template_name,
    const Builder::Requires requires,
    const std::string& entry_point) const {
  return std::make_shared<BuilderImpl>(
      library_->get(template_name), requires, entry_point);
}

ShaderManager::BuilderShPtrVector ShaderManager::createBuilderVector(
    const std::vector<Builder::ConstructionArgs>& builderArgs) const {
  BuilderShPtrVector rtn;
  for (const auto& args : builderArgs) {
    rtn.push_back(createBuilder(args.template_name, args.requires, args.entry_point));
  }
  return rtn;
}

ShaderManager::BuilderShPtr ShaderManager::cloneBuilder(const Builder& src) const {
  const auto src_impl = dynamic_cast<const BuilderImpl*>(&src);
  CHECK(src_impl);
  auto clone = std::make_shared<BuilderImpl>(
      src_impl->library_item_, src_impl->requires_, src_impl->entry_point_);
  clone->op_list_ = src_impl->op_list_;
  clone->subroutine_map_ = src_impl->subroutine_map_;

  clone->cache_.is_valid = src_impl->cache_.is_valid;
  clone->cache_.spirv = src_impl->cache_.spirv;
  clone->cache_.glsl = src_impl->cache_.glsl;
  clone->cache_.reflection = src_impl->cache_.reflection;  // @TODO(se) need this?

  return clone;
}

ShaderManager::BuilderShPtrVector ShaderManager::cloneBuilderVector(
    const BuilderShPtrVector& src_vector) const {
  BuilderShPtrVector rtn;
  for (const auto& src : src_vector) {
    rtn.push_back(std::move(cloneBuilder(*(src.get()))));
  }
  return rtn;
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

void ShaderManager::serializeBuilder(const Builder& builder,
                                     const std::string& filename) const {
  if (shader_artifacts_enabled_in_build()) {
    const auto impl = dynamic_cast<const BuilderImpl*>(&builder);
    CHECK(impl);

    if (!can_save_artifacts_) {
      LOG(WARNING) << "Unable to serialize shader builder, artifact saving unavailable";
      return;
    }

    rapidjson::Document doc;
    doc.SetObject();
    auto& allocator = doc.GetAllocator();

    // Shader template
    std::string name = std::get<Library::ItemPos::kName>(impl->library_item_);
    doc.AddMember("baseTemplate", name, allocator);

    // Entrypoint
    if (!impl->entry_point_.empty()) {
      doc.AddMember("entryPoint", impl->entry_point_, allocator);
    }

    // Operators
    if (!impl->op_list_.empty()) {
      using Pos = BuilderImpl::OpPos;
      rapidjson::Value op_array(rapidjson::kArrayType);
      for (const auto& op : impl->op_list_) {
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
    if (!impl->subroutine_map_.empty()) {
      rapidjson::Value sub_array(rapidjson::kArrayType);
      for (const auto& sub : impl->subroutine_map_) {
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
    std::string fullpath(artifact_path_ + filename + ".builder");
    std::fstream file(fullpath, std::fstream::out);
    if (!file) {
      LOG(WARNING) << "Failed to open builder serialization file \'" + fullpath + "\'.";
      return;
    }

    file << buffer.GetString();
  }
}

ShaderManager::BuilderShPtr ShaderManager::deserializeBuilder(
    const std::string& json_string) {
  using namespace rapidjson;

  // Initial parsing
  Document doc;
  if (doc.Parse(json_string.c_str()).HasParseError()) {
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

}  // namespace gfx
