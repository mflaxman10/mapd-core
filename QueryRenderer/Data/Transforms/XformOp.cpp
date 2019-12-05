#include "XformOp.h"
#include "AggXformOp.h"
#include "BaseXform.h"
#include "FormulaXformOp.h"
#include "Utils.h"

#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/QueryRendererContext.h"

#ifdef HAVE_CUDA
#include "../../Utils/CudaUtils.h"
#endif  // HAVE_CUDA

#include <QueryEngine/Execute.h>
#include <boost/algorithm/string/join.hpp>

namespace QueryRenderer {

using ::GfxDriver::BufferAttrType;
using ::GfxDriver::BufferLayoutShPtr;
using ::GfxDriver::GL::GLLayoutManagerBuffer;

void XformOp::validateNumericGLType(const QueryDataTableShPtr& inDataPtr,
                                    const CudaMappedBuffers::InputMap& inputs,
                                    const XformOp* currop) {
  for (const auto& inputinfo : inputs) {
    const auto attrType = inDataPtr->getAttributeGLType(inputinfo.attrName);
    RUNTIME_EX_ASSERT(
        attrType == BufferAttrType::kUint || attrType == BufferAttrType::kInt ||
            attrType == BufferAttrType::kFloat || attrType == BufferAttrType::kDouble ||
            attrType == BufferAttrType::kUint64 || attrType == BufferAttrType::kInt64,
        "Input \"" + inputinfo.attrName + "\" is of type " +
            ::GfxDriver::to_string_gl_enum(attrType) +
            ". Only numeric types are currently supported as generic gl inputs for "
            "transform operator " +
            to_string(currop->getOpType()) + ".");
  }
}

namespace {}  // namespace

std::pair<OpType, std::vector<AnyDataType>> XformOp::deserializeOperatorAndProps(
    const std::string& serialized_str) {
  std::istringstream ss(serialized_str);
  int i_op_type;
  ss >> i_op_type;
  auto op_type = static_cast<OpType>(i_op_type);
  std::vector<AnyDataType> props;
  switch (op_type) {
    case OpType::COUNT:
      props = OpSelector<OpType::COUNT>::type::deserializeProps(ss);
      break;
    case OpType::COUNT_VALID:
      props = OpSelector<OpType::COUNT_VALID>::type::deserializeProps(ss);
      break;
    case OpType::COUNT_MISSING:
      props = OpSelector<OpType::COUNT_MISSING>::type::deserializeProps(ss);
      break;
    case OpType::SUM:
      props = OpSelector<OpType::SUM>::type::deserializeProps(ss);
      break;
    case OpType::SQDIFFSUM:
      props = OpSelector<OpType::SQDIFFSUM>::type::deserializeProps(ss);
      break;
    case OpType::MIN:
      props = OpSelector<OpType::MIN>::type::deserializeProps(ss);
      break;
    case OpType::MAX:
      props = OpSelector<OpType::MAX>::type::deserializeProps(ss);
      break;
    case OpType::DISTINCT:
      props = OpSelector<OpType::DISTINCT>::type::deserializeProps(ss);
      break;
    case OpType::DISTINCT_HISTOGRAM:
      props = OpSelector<OpType::DISTINCT_HISTOGRAM>::type::deserializeProps(ss);
      break;
    case OpType::AVG:
      props = OpSelector<OpType::AVG>::type::deserializeProps(ss);
      break;
    case OpType::VARIANCE:
      props = OpSelector<OpType::VARIANCE>::type::deserializeProps(ss);
      break;
    case OpType::VARIANCEP:
      props = OpSelector<OpType::VARIANCEP>::type::deserializeProps(ss);
      break;
    case OpType::STDDEV:
      props = OpSelector<OpType::STDDEV>::type::deserializeProps(ss);
      break;
    case OpType::STDDEVP:
      props = OpSelector<OpType::STDDEVP>::type::deserializeProps(ss);
      break;
    case OpType::COUNTDISTINCT:
      props = OpSelector<OpType::COUNTDISTINCT>::type::deserializeProps(ss);
      break;
    case OpType::MEDIAN:
      props = OpSelector<OpType::MEDIAN>::type::deserializeProps(ss);
      break;
    case OpType::QUANTILE:
      props = OpSelector<OpType::QUANTILE>::type::deserializeProps(ss);
      break;
    case OpType::TOPK:
      props = OpSelector<OpType::TOPK>::type::deserializeProps(ss);
      break;
    case OpType::BOTTOMK:
      props = OpSelector<OpType::BOTTOMK>::type::deserializeProps(ss);
      break;
    case OpType::FORMULA:
      props = OpSelector<OpType::FORMULA>::type::deserializeProps(ss);
      break;
    case OpType::NON_CLIENT_FACING_SEPARATOR:
    case OpType::MAX_OP_TYPE:
      CHECK(false);
  }

  return std::make_pair(op_type, std::move(props));
}

std::string XformOp::serializeOperatorProps(const XformOp* op) {
  std::stringstream stream;
  op->_serialize(stream);
  return stream.str();
}

std::string XformOp::serializeOperatorProps(const XformOp& op) {
  return serializeOperatorProps(&op);
}

std::pair<OpType, std::string> XformOp::getOpTypeAndSerializeOperatorFromJSONObj(
    const JSONLocation& json_loc) {
  std::string whichOpStr;
  if (json_loc.isObject()) {
    const auto optype_loc = json_loc.getMember(JSONSchema_v1::Xform::kTypeProp);
    if (!optype_loc.isValid() || !optype_loc.isString()) {
      throw std::runtime_error("Invalid transform operator: " +
                               RapidJSONUtils::getObjAsString(json_loc.getValueRef()) +
                               ". Transform operator objects must contain a \"" +
                               std::string(JSONSchema_v1::Xform::kTypeProp) +
                               "\" string property.");
    }
    whichOpStr = optype_loc.getString();
  } else if (json_loc.isString()) {
    whichOpStr = json_loc.getString();
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        json_loc,
        "Invalid transform operator. Transform operator objects must be a string or an "
        "object."));
  }

  const auto whichOp = convertStringToOpTypeEnum(whichOpStr);
  RUNTIME_EX_ASSERT(
      whichOp >= 0,
      RapidJSONUtils::createJsonParseError(
          json_loc,
          "Invalid transform operator type: \"" + whichOpStr + "\" from json" +
              RapidJSONUtils::getObjAsString(json_loc.getValueRef()) + "."));

  auto op_type = static_cast<OpType>(whichOp);
  std::stringstream ss;
  ss << serializeOpType(static_cast<OpType>(whichOp));
  if (json_loc.isObject()) {
    switch (op_type) {
      case OpType::COUNT:
        OpSelector<OpType::COUNT>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::COUNT_VALID:
        OpSelector<OpType::COUNT_VALID>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::COUNT_MISSING:
        OpSelector<OpType::COUNT_MISSING>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::SUM:
        OpSelector<OpType::SUM>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::SQDIFFSUM:
        OpSelector<OpType::SQDIFFSUM>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::MIN:
        OpSelector<OpType::MIN>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::MAX:
        OpSelector<OpType::MAX>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::DISTINCT:
        OpSelector<OpType::DISTINCT>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::DISTINCT_HISTOGRAM:
        OpSelector<OpType::DISTINCT_HISTOGRAM>::type::serializePropsFromJSONObj(ss,
                                                                                json_loc);
        break;
      case OpType::AVG:
        OpSelector<OpType::AVG>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::VARIANCE:
        OpSelector<OpType::VARIANCE>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::VARIANCEP:
        OpSelector<OpType::VARIANCEP>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::STDDEV:
        OpSelector<OpType::STDDEV>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::STDDEVP:
        OpSelector<OpType::STDDEVP>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::COUNTDISTINCT:
        OpSelector<OpType::COUNTDISTINCT>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::MEDIAN:
        OpSelector<OpType::MEDIAN>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::QUANTILE:
        OpSelector<OpType::QUANTILE>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::TOPK:
        OpSelector<OpType::TOPK>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::BOTTOMK:
        OpSelector<OpType::BOTTOMK>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::FORMULA:
        OpSelector<OpType::FORMULA>::type::serializePropsFromJSONObj(ss, json_loc);
        break;
      case OpType::NON_CLIENT_FACING_SEPARATOR:
      case OpType::MAX_OP_TYPE:
        CHECK(false);
    }
  }
  return std::make_pair(op_type, ss.str());
}

void XformOp::_serialize(std::stringstream& ss) const {
  ss << serializeOpType(getOpType());
  _serializeProps(ss);
}

XformOp::XformOp(const XformShPtr& prntXform,
                 const CudaMappedBuffers::InputMap& inputs,
                 const bool isVectorOp)
    : _prntXform(prntXform)
    , _inputs(inputs)
    , _cachedResult({false, nullptr})
    , _dirty(true)
    , _isVector(isVectorOp) {}

XformOp::XformOp(const XformShPtr& prntXform,
                 const CudaMappedBuffers::InputInfo& inputInfo,
                 const bool isVectorOp)
    : _prntXform(prntXform)
    , _cachedResult({false, nullptr})
    , _dirty(true)
    , _isVector(isVectorOp) {
  _inputs.emplace(inputInfo);
}

XformOp::XformOp(const XformShPtr& prntXform,
                 const std::vector<CudaMappedBuffers::InputInfo>& allInputInfo,
                 const bool isVectorOp)
    : _prntXform(prntXform)
    , _cachedResult({false, nullptr})
    , _dirty(true)
    , _isVector(isVectorOp) {
  std::for_each(allInputInfo.begin(), allInputInfo.end(), [this](const auto& inputinfo) {
    _inputs.emplace(inputinfo);
  });
}

std::unordered_set<std::string> XformOp::getInputAttrNames() const {
  std::unordered_set<std::string> rtn;
  std::transform(_inputs.begin(),
                 _inputs.end(),
                 std::inserter(rtn, rtn.end()),
                 [](const auto& input) { return input.attrName; });
  return rtn;
}

XformOp::operator std::string() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  return "{source: \"" + prntXform->getSourceDataTableName() + "\", inputs: [" +
         boost::algorithm::join(getInputAttrNames(), ", ") +
         "], operator: " + getOpTypeAsStr() + "}";
}

void XformOp::_validateInputs() const {
  // Defaults to checking basic numeric input types
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(inDataPtr);
  if (dataPtr) {
    for (const auto& inputinfo : _inputs) {
      auto querydatalayout = getDataLayoutForAttribute(inDataPtr, inputinfo.attrName);
      CHECK(querydatalayout);
      const auto& typeinfo = querydatalayout->getAttrSQLTypeInfoRef(inputinfo.attrName);
      RUNTIME_EX_ASSERT(typeinfo.is_number(),
                        "Input \"" + inputinfo.attrName + "\" is of type " +
                            typeinfo.get_type_name() +
                            ". Only numeric types are currently supported as inputs for "
                            "aggregate transform operator " +
                            to_string(getOpType()) + ".");
    }
  } else {
    validateNumericGLType(inDataPtr, _inputs, this);
  }
}

template <>
XformOp::TypedArrayResult<std::string> XformOp::evaluateVector<std::string>(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers) {
  RUNTIME_EX_ASSERT(
      _isVector,
      std::string(*this) +
          ": Cannot evaluate to a vector. This op results in singular value.");

  const auto typeinfo = getOutputType();
  RUNTIME_EX_ASSERT(
      typeinfo.is_string() && typeinfo.get_compression() == kENCODING_DICT,
      std::string(*this) +
          ": Cannot evaluate operator to a vector of strings. The output is not a "
          "dict-encoded string. It is a " +
          typeinfo.get_type_name() +
          ". Only dict-encoded strings are supported for evaluating to string.");

  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  auto sqlDataTable = dynamic_cast<BaseQueryDataTableSQLJSON*>(inDataPtr.get());
  CHECK(sqlDataTable) << std::string(*this) << ": invalid input table";
  RUNTIME_EX_ASSERT(_inputs.size() == 1,
                    std::string(*this) +
                        ": Cannot evaluate operator to a vector of strings. The output "
                        "has multiple inputs. Only "
                        "outputs with a single input can currently be evaluated to a "
                        "vector of strings.");

  const auto itr = _inputs.begin();
  auto layout = getDataLayoutForAttribute(inDataPtr, itr->attrName);
  CHECK(layout) << std::string(*this) << ": Layout can't be found for: " << itr->attrName
                << " in table " << sqlDataTable->getName();

  auto evalResult = evaluate(evaluatorName, mappedBuffers);
  if (!evalResult.eval_finished) {
    return {false, std::vector<std::string>()};
  }
  auto dataResults = evalResult.getDataResults();
  CHECK_EQ(dataResults.size(), 1u);
  CHECK(dataResults[0]);
  CHECK(dataResults[0]->isVector());
  auto ids = dataResults[0]->getVectorVal<int>();

  const auto render_query_runner = prntXform->_ctx.getRenderQueryRunner();
  CHECK(render_query_runner);

  return {evalResult.eval_finished,
          render_query_runner->getStringsFromIds(itr->attrName,
                                                 ids,
                                                 layout.get(),
                                                 sqlDataTable->getResultRows(),
                                                 sqlDataTable->getRowSetMemoryOwner())};
}

const XformOp::EvalResult XformOp::evaluate(const std::string& evaluatorName,
                                            CudaMappedBuffers* mappedBuffers) {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);

  std::unique_ptr<CudaMappedBuffers> myMappedBuffers;
  CudaMappedBuffers* myMappedBuffersPtr = mappedBuffers;
  if (!myMappedBuffersPtr) {
    myMappedBuffers = std::make_unique<CudaMappedBuffers>(
        prntXform->_ctx.getCudaMgr(), prntXform->_ctx.getGlobalContext());
    myMappedBuffersPtr = myMappedBuffers.get();
  }

  return evaluateInternal(evaluatorName, myMappedBuffersPtr);
}

const CudaMgr_Namespace::CudaMgr* XformOp::getCudaMgr() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  return prntXform->_ctx.getCudaMgr();
}

const QueryRendererContext& XformOp::getRenderContext() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  return prntXform->_ctx;
}

QueryRendererContext& XformOp::getRenderContextNonConst() {
  return const_cast<QueryRendererContext&>(getRenderContext());
}

const XformOp::EvalResult XformOp::evaluateInternal(const std::string& evaluatorName,
                                                    CudaMappedBuffers* mapped_buffers) {
  if (_dirty) {
    EvaluatedDepOpMap dependentVals;
    auto depInfoPtr = _getDependencyOps();

    _dirty = false;

    auto& eval_finished = _cachedResult.eval_finished;
    eval_finished = true;
    if (depInfoPtr) {
      for (auto& item : *depInfoPtr) {
        auto evalInfo = item.second->evaluateInternal(evaluatorName, mapped_buffers);
        eval_finished = eval_finished && evalInfo.eval_finished;

        if (eval_finished) {
          auto insert = dependentVals.insert({item.first, evalInfo.op_eval_ptr});
          CHECK(insert.second);
        }
      }
    }

    if (!eval_finished) {
      return {eval_finished, nullptr};
    }

    _cachedResult = _evaluate(evaluatorName, mapped_buffers, dependentVals);
  }

  return _cachedResult;
}

XformOpShPtr XformOp::getDependency(const std::string& depInputAttr,
                                    const std::string& depOpType) const {
  const auto depoutputs = _getDepOpDefsMap();
  RUNTIME_EX_ASSERT(
      depoutputs,
      "The operator: " + std::string(*this) + " does not support a dependencies");

  RUNTIME_EX_ASSERT(_isValidDepInput(depInputAttr),
                    "The operator: " + std::string(*this) +
                        " does not support a dependency with input name: \"" +
                        depInputAttr + "\".");

  auto attritr = depoutputs->find(depOpType);
  RUNTIME_EX_ASSERT(attritr != depoutputs->end(),
                    "The operator: " + std::string(*this) +
                        " does not support a dependency of type: \"" + depOpType + "\".");

  auto opmap = _getDependencyOps(&depOpType);
  CHECK(opmap) << "Ops with dependencies need this defined";
  return opmap->at(attritr->second);
}

void XformOp::setDirty() {
  _dirty = true;

  bool cleanup = false;
  for (auto& item : _dependents) {
    auto ptr = item.second.lock();
    if (ptr) {
      ptr->setDirty();
    } else {
      cleanup = true;
    }
  }
  if (cleanup) {
    _cleanupDependents();
  }
}

void XformOp::clearCacheWithoutPropagatingDirtyFlag() {
  // NOTE: we're not propagating the dirty flag here to this op's dependents
  // This needs to be called in the specific instance where this data isn't
  // necessary anymore, but a dependent's data is.
  // A node is deemed unnecessary if all it's dependent nodes are not dirty.
  // This is used to clean up memory in cases where an op node is hanging onto a lot
  // of data that a user isn't directly using (such as AggDistinctHistogramOp, which
  // is a hidden op)
  // TODO(croot): should we really be doing this? Or should we still hang onto the
  // memory? There could be cases where haning onto it might be useful, but I've
  // yet to see a compelling case, tho going to a proper reactive dataflow representation
  // may change that.
  if (!_cachedResult.eval_finished) {
    return;
  }

  for (auto& item : _dependents) {
    auto ptr = item.second.lock();
    if (ptr && (ptr->_dirty || !ptr->_cachedResult.eval_finished)) {
      return;
    }
  }
  _cachedResult.reset();
  _dirty = true;
}

void XformOp::setDependent(const XformOpWkPtr& op) {
  auto opptr = op.lock();
  if (opptr) {
    _dependents.insert({opptr.get(), opptr});
  }

  _cleanupDependents();
}

void XformOp::_cleanupDependents() {
  auto itr = _dependents.begin();
  while (itr != _dependents.end()) {
    if (itr->second.expired()) {
      itr = _dependents.erase(itr);
    } else {
      ++itr;
    }
  }
}

}  // namespace QueryRenderer
