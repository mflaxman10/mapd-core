#include "AggXform.h"
#include <Rendering/Renderer/GL/Resources/GLBufferLayout.h>
#include "../../QueryRendererContext.h"
#include "../../Utils/RapidJSONUtils.h"
#include "../../Utils/StringUtils.h"
#include "../Utils.h"

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLBufferAttrType;
using ::Rendering::GL::Resources::GLInterleavedBufferLayout;
using ::Rendering::GL::Resources::GLInterleavedBufferLayoutShPtr;

namespace {

void buildAggDependencyGraph(AggXform::OperatorMap_by_NameAndType& opNameTypeMap,
                             AggXform::OperatorMap_by_NameAndType& tmpOpNameTypeMap,
                             const AggOpShPtr& op) {
  if (op->isDependentOp()) {
    auto allDepInfo = op->getRequiredDependencyInfo();
    for (auto& depInfo : allDepInfo) {
      for (auto& depop : depInfo.second) {
        auto key = std::make_tuple(depInfo.first, depop);
        auto itr = opNameTypeMap.find(key);
        if (itr != opNameTypeMap.end()) {
          op->setDependency(*itr);
          (*itr)->setDependent(op);
        } else if ((itr = tmpOpNameTypeMap.find(key)) != tmpOpNameTypeMap.end()) {
          op->setDependency(*itr);
          (*itr)->setDependent(op);
        } else {
          auto dep = op->getDependency(depInfo.first, depop);
          dep->setDependent(op);
          auto aggdep = std::dynamic_pointer_cast<AggOp>(dep);
          CHECK(aggdep);
          CHECK(tmpOpNameTypeMap.insert(aggdep).second);
          buildAggDependencyGraph(opNameTypeMap, tmpOpNameTypeMap, aggdep);
        }
      }
    }
  }
}

}  // namespace

AggXform::AggXform(const QueryRendererContextShPtr& ctx,
                   const QueryDataTableShPtr& dataPtr)
    : BaseXform(ctx, dataPtr) {}

void AggXform::_initialize(const XformShPtr& ptr,
                           const rapidjson::Value& obj,
                           const rapidjson::Pointer& objPath) {
  _initFromJSONObj(ptr, obj, objPath);
}

bool AggXform::hasOutput(const std::string& output) const {
  return _outputs.find(output) != _outputs.end();
}

const XformOpShPtr AggXform::getOutputOp(const std::string& output) const {
  auto itr = _outputs.find(output);
  RUNTIME_EX_ASSERT(
      itr != _outputs.end(),
      std::string(*this) + ": Transform does not have output \"" + output + "\".");
  return itr->second.second;
}

std::set<std::string> AggXform::getAllOutputNames() const {
  std::set<std::string> rtn;
  std::transform(_outputs.begin(),
                 _outputs.end(),
                 std::inserter(rtn, rtn.begin()),
                 [](const auto& item) { return item.first; });
  return rtn;
}

AggXform::operator std::string() const {
  std::vector<std::string> outputstrs;
  std::transform(_outputs.begin(),
                 _outputs.end(),
                 std::back_inserter(outputstrs),
                 [](const auto& item) { return item.first; });
  return "[" + _printInfo() + ", outputs: " + to_string(outputstrs) + "]";
}

void AggXform::_initFromJSONObj(const XformShPtr& ptr,
                                const rapidjson::Value& obj,
                                const rapidjson::Pointer& objPath) {
  CHECK(_dataPtr);
  RUNTIME_EX_ASSERT(
      isBaseDataTableType(_dataPtr->getType()),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(),
          obj,
          "Aggregator transform objects only support aggregation on input data of one of "
          "these types " +
              getBaseDataTableTypesAsStr() + ". The input data table is of type " +
              to_string(_dataPtr->getType()) + "."));

  auto jsonDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
  CHECK(jsonDataPtr);

  rapidjson::Value::ConstMemberIterator fieldItr, opsItr, asItr;
  const std::string fieldProp = "fields", opsProp = "ops", asProp = "as";
  RUNTIME_EX_ASSERT((fieldItr = obj.FindMember(fieldProp.c_str())) != obj.MemberEnd() &&
                        fieldItr->value.IsArray(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        obj,
                        "Aggregator transform object must contain a \"" + fieldProp +
                            "\" property and it must be an array of strings."));

  RUNTIME_EX_ASSERT((opsItr = obj.FindMember(opsProp.c_str())) != obj.MemberEnd() &&
                        opsItr->value.IsArray() &&
                        opsItr->value.Size() == fieldItr->value.Size(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj,
                        "Aggregator transform object must contain an \"" + opsProp +
                            "\" property and it must be an array of strings with the "
                            "same number of elements as the \"" +
                            fieldProp + "\" property."));

  RUNTIME_EX_ASSERT((asItr = obj.FindMember(asProp.c_str())) != obj.MemberEnd() &&
                        asItr->value.IsArray() &&
                        asItr->value.Size() == fieldItr->value.Size(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj,
                        "Aggregator transform object must contain an \"" + asProp +
                            "\" property and it must be an array of strings with the "
                            "same number of elements as the \"" +
                            fieldProp + "\" property."));

  const auto &fieldArray = fieldItr->value, &opsArray = opsItr->value,
             &asArray = asItr->value;

  // TODO(croot): have a setting to switch between interleaved/sequential buffer
  // layouts?
  // clear out existing outputs
  _ops.clear();
  _tmpops.clear();
  _outputs.clear();

  std::vector<QueryDataLayout::AliasInfo> attrInfo;
  std::shared_ptr<std::unordered_set<std::string>> visitedInputs(
      new std::unordered_set<std::string>());
  for (int i = 0; i < static_cast<int>(fieldArray.Size()); ++i) {
    RUNTIME_EX_ASSERT(
        fieldArray[i].IsString(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            fieldItr->value,
            "The value of index " + std::to_string(i) + " in the \"" + fieldProp +
                "\" array has the value " +
                RapidJSONUtils::getObjAsString(fieldArray[i]) +
                " which is not a string. All elements of the \"" + fieldProp +
                "\" property array must be strings referencing columns in the data "
                "source. The available columns are " +
                to_string(_dataPtr->getAllAttrNames())));

    const auto colName = std::string(fieldArray[i].GetString());
    const bool attrExistsInData = _dataPtr->hasAttribute(colName);
    QueryDataLayoutShPtr distribAggLayout =
        (!attrExistsInData && (_ctx->isAggregatorRender() || _ctx->isLeafRender())
             ? getDataLayoutForAttribute(_dataPtr, colName)
             : nullptr);
    RUNTIME_EX_ASSERT(attrExistsInData || distribAggLayout,
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          fieldItr->value,
                          "The column \"" + colName + "\" specified at index " +
                              std::to_string(i) + " in the \"" + fieldProp +
                              "\" property array does not exist in the data source. The "
                              "available columns are " +
                              to_string(_dataPtr->getAllAttrNames())));

    bool isObjDefinedOp = opsArray[i].IsObject();
    OpType opType;
    std::string serializedOp;
    try {
      std::tie(opType, serializedOp) =
          XformOp::getOpTypeAndSerializeOperatorFromJSONObj(opsArray[i]);
    } catch (std::runtime_error& err) {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(),
          opsItr->value,
          "Error parsing the value of index " + std::to_string(i) + " in the \"" +
              opsProp + "\" array. " + err.what()));
    }

    RUNTIME_EX_ASSERT(
        isAggOpType(opType),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            opsItr->value,
            "The value of index " + std::to_string(i) + " in the \"" + opsProp +
                "\" array has the value " + RapidJSONUtils::getObjAsString(opsArray[i]) +
                " but it is not an aggregation operator. It must be one of the "
                "strings: " +
                getAggOpsAsStr() + "."));

    RUNTIME_EX_ASSERT(
        asArray[i].IsString(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            asItr->value,
            "The value of index " + std::to_string(i) + " in the \"" + asProp +
                "\" array has the value " + RapidJSONUtils::getObjAsString(asArray[i]) +
                " which is not a string. All elements of the \"" + asProp +
                "\" property array must be unique strings."));

    auto outitr = _outputs.find(makeLowerCase(asArray[i].GetString()));
    RUNTIME_EX_ASSERT(
        outitr == _outputs.end(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            asItr->value,
            "The value of index " + std::to_string(i) + " in the \"" + asProp +
                "\" array with the value\"" + RapidJSONUtils::getObjAsString(asArray[i]) +
                "\" is a duplicate of the element at index " +
                std::to_string(outitr->second.first) + ". All elements of the \"" +
                asProp + "\" property array must be unique strings."));

    auto attrDataLayout = _dataPtr->getAttributeGLDataLayout(colName);
    CHECK(attrDataLayout);

    const auto typeInfo = _dataPtr->getAttributeTypeInfo(colName);
    const CudaMappedBuffers::InputInfo inputinfo{colName, typeInfo, attrDataLayout};

    auto& operatorNameTypeMap = _ops.get<OpByNameAndType>();
    auto opmapItr = operatorNameTypeMap.find(std::make_tuple(colName, serializedOp));
    if (opmapItr == operatorNameTypeMap.end()) {
      std::pair<OperatorMap_by_NameAndType::iterator, bool> opinsert;
      try {
        switch (opType) {
          case OpType::COUNT:
            opinsert = operatorNameTypeMap.emplace(
                new AggCountOp(ptr, inputinfo, visitedInputs));
            break;
          case OpType::COUNT_VALID:
            opinsert = operatorNameTypeMap.emplace(
                new AggValidOp(ptr, inputinfo, visitedInputs));
            break;
          case OpType::COUNT_MISSING:
            opinsert = operatorNameTypeMap.emplace(
                new AggMissingOp(ptr, inputinfo, visitedInputs));
            break;
          case OpType::MIN:
            opinsert =
                operatorNameTypeMap.emplace(new AggMinOp(ptr, inputinfo, visitedInputs));
            break;
          case OpType::MAX:
            opinsert =
                operatorNameTypeMap.emplace(new AggMaxOp(ptr, inputinfo, visitedInputs));
            break;
          case OpType::SUM:
            opinsert =
                operatorNameTypeMap.emplace(new AggSumOp(ptr, inputinfo, visitedInputs));
            break;
          case OpType::AVG:
            opinsert =
                operatorNameTypeMap.emplace(new AggAvgOp(ptr, inputinfo, visitedInputs));
            break;
          case OpType::VARIANCE:
            opinsert = operatorNameTypeMap.emplace(
                new AggVarianceOp(ptr, inputinfo, visitedInputs, false));
            break;
          case OpType::VARIANCEP:
            opinsert = operatorNameTypeMap.emplace(
                new AggVarianceOp(ptr, inputinfo, visitedInputs, true));
            break;
          case OpType::STDDEV:
            opinsert = operatorNameTypeMap.emplace(
                new AggStdDevOp(ptr, inputinfo, visitedInputs, false));
            break;
          case OpType::STDDEVP:
            opinsert = operatorNameTypeMap.emplace(
                new AggStdDevOp(ptr, inputinfo, visitedInputs, true));
            break;
          case OpType::DISTINCT:
            opinsert = operatorNameTypeMap.emplace(
                new AggDistinctOp(ptr, inputinfo, visitedInputs));
            break;
          case OpType::COUNTDISTINCT:
            opinsert = operatorNameTypeMap.emplace(
                new AggCountDistinctOp(ptr, inputinfo, visitedInputs));
            break;
          case OpType::MEDIAN:
            if (isObjDefinedOp) {
              opinsert = operatorNameTypeMap.emplace(
                  new AggQuantileOp(ptr, inputinfo, visitedInputs, opsArray[i]));
            } else {
              opinsert = operatorNameTypeMap.emplace(
                  new AggQuantileOp(ptr, inputinfo, visitedInputs, 2, false));
            }
            break;
          case OpType::QUANTILE:
            if (isObjDefinedOp) {
              opinsert = operatorNameTypeMap.emplace(
                  new AggQuantileOp(ptr, inputinfo, visitedInputs, opsArray[i]));
            } else {
              opinsert = operatorNameTypeMap.emplace(
                  new AggQuantileOp(ptr, inputinfo, visitedInputs, 4, false));
            }
            break;
          case OpType::NON_CLIENT_FACING_SEPARATOR:
          case OpType::SQDIFFSUM:
          case OpType::DISTINCT_HISTOGRAM:
          case OpType::FORMULA:
          case OpType::TOPK:
          case OpType::BOTTOMK:
          case OpType::MAX_OP_TYPE:
            CHECK(false);
        }
      } catch (std::runtime_error& err) {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            obj,
            "The column \"" + colName + "\" specified at index " + std::to_string(i) +
                " in the \"" + fieldProp + "\" property array is not valid. " +
                err.what()));
      }
      CHECK(opinsert.second);
      opmapItr = opinsert.first;
    }
    auto insert = _outputs.insert(std::make_pair(std::string(asArray[i].GetString()),
                                                 std::make_pair(i, *opmapItr)));
    CHECK(insert.second);

    attrInfo.emplace_back(insert.first->first, (*opmapItr)->getOutputType());
  }

  // update ops with dependencies that are being asked to be evaluated by the user
  // to avoid duplicating calculations
  auto& opNameTypeMap = _ops.get<OpByNameAndType>();
  auto& tmpOpNameTypeMap = _tmpops.get<OpByNameAndType>();
  for (auto& item : opNameTypeMap) {
    buildAggDependencyGraph(opNameTypeMap, tmpOpNameTypeMap, item);
  }

  _dataLayoutPtr.reset(new QueryDataLayout(std::move(attrInfo)));
}

void AggXform::_markAggOpsDirtyAfterRenderStepInternal(const std::string& evaluatorName) {
  const auto& aggMap =
      _ctx->getAggDataMapRef(QueryRendererContext::DistribDataAggMode::POST_AGGREGATION);

  auto& opNameTypeMap = _ops.get<OpByNameAndType>();
  auto& tmpOpNameTypeMap = _tmpops.get<OpByNameAndType>();
  try {
    auto& tablemap = aggMap.at(evaluatorName);
    auto& attrmap = tablemap.at(getSourceDataTableName());
    for (auto& attr_item : attrmap) {
      for (auto& op_item : attr_item.second) {
        auto key = std::make_tuple(attr_item.first, op_item.first);
        auto opitr = opNameTypeMap.find(key);
        if (opitr != opNameTypeMap.end()) {
          (*opitr)->setDirty();
        } else if ((opitr = tmpOpNameTypeMap.find(key)) != tmpOpNameTypeMap.end()) {
          (*opitr)->setDirty();
        }
      }
    }
  } catch (std::out_of_range& err) {
    // pass thru
  }
}

void AggXform::_clearNonPublicFacingOpDataAfterVegaUpdateInternal() {
  // go thru all the temporary (on non-public facing) ops in the
  // operator dependency graph and clear out their cached data
  // This should be called after a successful JSON update to clear out
  // unused data as that cached data isn't necessary anymore.
  // But in doing so, don't propogate the dirty flag.
  for (auto& tmpop : _tmpops) {
    tmpop->clearCacheWithoutPropagatingDirtyFlag();
  }
}

}  // namespace QueryRenderer
