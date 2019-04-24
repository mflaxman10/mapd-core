#include "ShaderManager.h"
#include "Library.h"
#ifdef HAVE_SPIRV
#include <glslang/Public/ShaderLang.h>
#include "GlslangWrapper.h"
#endif

#include "../RenderError.h"

#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>

#include <regex>
#include <utility>

namespace GfxDriver {

#ifdef HAVE_SPIRV
static EShLanguage shaderStageToGlslEnum(ShaderStage eStage) {
  switch (eStage) {
    case ShaderStage::kVertex:
      return EShLangVertex;
    case ShaderStage::kFragment:
      return EShLangFragment;
    case ShaderStage::kGeometry:
      return EShLangGeometry;
  }
  THROW_RUNTIME_EX("Unknown shader stage");
  return EShLangVertex;
}
#endif

//
// ShaderManager
//
ShaderManager::ShaderManager(LibraryUqPtr library) : _library(std::move(library)) {
  CHECK(_library);
#ifdef HAVE_SPIRV
  _glslangWrapper = std::make_unique<GlslangWrapper>(*_library);
#endif
}

ShaderManager::~ShaderManager() {
#ifdef HAVE_SPIRV
  _glslangWrapper = nullptr;
#endif
  _library = nullptr;
}

constexpr char shader_header[] = R"(#version 450 core
#extension GL_EXT_shader_explicit_arithmetic_types : enable
#extension GL_GOOGLE_include_directive : enable

)";

void ShaderManager::init(const std::string& typeDefinesMacro,
                         const std::string& extensionStr) {
  _typeDefinesMacro = typeDefinesMacro;
  _extensionStr = extensionStr;
  // TODO: use #include for type defines?
  // TODO: string_view all the things
  _spirvPreambleStr = shader_header + _typeDefinesMacro;
}

const std::string& ShaderManager::getTemplate(const std::string& internalPath) const {
  CHECK(_library);
  return _library->get(internalPath);
}

namespace {
//
// Builder implementation (internal / private)
//
class BuilderImpl : public ShaderManager::Builder {
 public:
  explicit BuilderImpl(const std::string& baseTemplateName);
  ~BuilderImpl() override;

  // from Builder
  std::string makeTag(const std::string& name) const final;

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
  void clearOperators() final;

 private:
  std::string _baseTemplateName;

  enum class OpType {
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
  void _addOperator(OpType type,
                    std::string str1 = std::string(),
                    std::string str2 = std::string(),
                    bool isRequired = false);

  std::vector<Operator> _opList;
  SubroutineMap _subroutineMap;

  friend class ::GfxDriver::ShaderManager;
};

constexpr char tag_open = '<';
constexpr char tag_close = '>';

BuilderImpl::BuilderImpl(const std::string& baseTemplateName)
    : _baseTemplateName(baseTemplateName) {}
BuilderImpl::~BuilderImpl() {}

void BuilderImpl::_addOperator(OpType type,
                               std::string str1,
                               std::string str2,
                               bool required) {
  _opList.emplace_back(std::make_tuple(type, std::move(str1), std::move(str2), required));
}

std::string BuilderImpl::makeTag(const std::string& name) const {
  return std::string(tag_open + name + tag_close);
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
  _subroutineMap[call] = {target, isRequired};
}

const SubroutineMap& BuilderImpl::getSubroutineMap() const {
  return _subroutineMap;
}

using str_itr = std::string::iterator;
using str_itr_range = boost::iterator_range<str_itr>;

str_itr_range get_function_bounds(std::string& codeStr, const std::string& funcName) {
  std::string regex_str =
      "\\h*\\w+\\h+" + funcName + "\\h*\\([\\w\\h\\v,]*\\)\\h*\\v*\\{";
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

void BuilderImpl::clearOperators() {
  _opList.clear();
}

}  // namespace

std::string ShaderManager::_processOperators(const Builder& builder,
                                             const std::string& templatePrefix,
                                             SubroutineMap* rebindMap) const {
  const auto impl = dynamic_cast<const BuilderImpl*>(&builder);
  CHECK(impl);

  // Template prefix is just for the base template, and allow pre-pending 'Spirv/'
  // when building spirv shaders.
  // TODO(scb): clean this out when we move fully to spirv
  std::string output = _library->get(templatePrefix + impl->_baseTemplateName);
  CHECK(!output.empty());

  using OpType = BuilderImpl::OpType;
  using Pos = BuilderImpl::OpPos;

  for (const auto& op : impl->_opList) {
    switch (std::get<Pos::kType>(op)) {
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
  return output;
}

std::string ShaderManager::buildGlslSubString(const Builder& builder) const {
  return _processOperators(builder, std::string(), nullptr);
}

std::string ShaderManager::buildGlsl(const Builder& builder) const {
  auto output = _processOperators(builder, std::string(), nullptr);

  // Add any preamble information
  // TODO(scb): on the Spirv path this is handled by glslang
  std::regex versionRegex("#version\\s+\\d+\\s+core\\s*");
  std::smatch versionMatch;

  size_t idx = 0;
  if (std::regex_search(output, versionMatch, versionRegex)) {
    idx = versionMatch.position() + versionMatch.length();
  }

  output.insert(idx, _extensionStr + "\n" + _typeDefinesMacro);

  return output;
}

#ifdef HAVE_SPIRV
// For Spirv, we generate a Glsl string and a function call replace map. This
// encapsulates both the kReplaceFuncCall operator and subroutines. These get passed
// to glslang which first parses the GLSL into ASTs. We then traverse that tree
// replacing function call nodes with their new targets.
//
// For OpenGL Spirv we'll also need to deal with making sure the UBOs are unique across
// stages
spirv_t ShaderManager::buildSpirv(const Builder& builder, ShaderStage eStage) {
  const auto impl = dynamic_cast<const BuilderImpl*>(&builder);
  CHECK(impl);

  // We need to build a unified function call replacement map to handle both subroutine
  // call rebinding and plain replacement operators. This can all be cleaned up once
  // we commit to Spirv exclusively and ditch the pure GLSL path.
  SubroutineMap func_rebind_map(impl->_subroutineMap.begin(), impl->_subroutineMap.end());

  auto output = _processOperators(builder, "Spirv/", &func_rebind_map);

  spirv_t rtn = _glslangWrapper->glslToSpirv(
      output, _spirvPreambleStr, shaderStageToGlslEnum(eStage), func_rebind_map, true);
  // TODO: spirv-opt pass / reflection
  return rtn;
}
#endif

ShaderManager::BuilderUqPtr ShaderManager::createBuilder(
    const std::string& templateName) const {
  return std::make_unique<BuilderImpl>(templateName);
}

ShaderManager::BuilderUqPtr ShaderManager::cloneBuilder(const Builder& src) const {
  const auto src_impl = dynamic_cast<const BuilderImpl*>(&src);
  CHECK(src_impl);
  auto clone = std::make_unique<BuilderImpl>(src_impl->_baseTemplateName);
  clone->_opList = src_impl->_opList;
  clone->_subroutineMap = src_impl->_subroutineMap;
  return clone;
}

SubroutineMap ShaderManager::mergeSubroutineMaps(
    const std::vector<BuilderUqPtr>& builders) const {
  CHECK(builders.size());
  SubroutineMap merged_map;
  for (const auto& b : builders) {
    const auto& src = b->getSubroutineMap();
    merged_map.insert(src.begin(), src.end());
  }
  return merged_map;
}

}  // namespace GfxDriver
