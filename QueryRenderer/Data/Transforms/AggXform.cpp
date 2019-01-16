#include "AggXform.h"
#include <GfxDriver/Drivers/GL/Resources/GLBufferLayout.h>
#include "../../QueryRendererContext.h"
#include "../../Utils/RapidJSONUtils.h"
#include "../../Utils/StringUtils.h"
#include "../Utils.h"
#include "Utils.h"

namespace QueryRenderer {

using ::GfxDriver::GL::GLBufferAttrType;
using ::GfxDriver::GL::GLInterleavedBufferLayout;
using ::GfxDriver::GL::GLInterleavedBufferLayoutShPtr;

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

void AggXform::_initialize(const XformShPtr& ptr, const JSONLocation& obj_loc) {
  _initFromJSONObj(ptr, obj_loc);
}

bool AggXform::hasOutput(const std::string& output) const {
  return _outputs.find(output) != _outputs.end();
}

const XformOpShPtr AggXform::getOutputOp(const std::string& output) const {
  auto itr = _outputs.find(output);
  RUNTIME_EX_ASSERT(itr != _outputs.end(),
                    "Transform of type " + to_string(getXformType()) +
                        " does not have output \"" + output + "\".");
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

void AggXform::_initFromJSONObj(const XformShPtr& ptr, const JSONLocation& obj_loc) {
  CHECK(_dataPtr);
  RUNTIME_EX_ASSERT(
      isBaseDataTableType(_dataPtr->getType()),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          obj_loc.getValueRef(),
          "Aggregator transform objects only support aggregation on input data of one of "
          "these types " +
              getBaseDataTableTypesAsStr() + ". The input data table is of type " +
              to_string(_dataPtr->getType()) + "."));

  auto jsonDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
  CHECK(jsonDataPtr);

  const auto field_loc = obj_loc.getMember(JSONSchema_v1::Xform::kFieldProp);
  RUNTIME_EX_ASSERT(
      field_loc.isValid() && field_loc.isArray(),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          field_loc.isValid() ? field_loc.getValueRef() : obj_loc.getValueRef(),
          "Aggregator transform object must contain a \"" +
              std::string(JSONSchema_v1::Xform::kFieldProp) +
              "\" property and it must be an array of strings."));

  const auto ops_loc = obj_loc.getMember(JSONSchema_v1::Xform::kOpsProp);
  RUNTIME_EX_ASSERT(
      ops_loc.isValid() && ops_loc.isArray() && ops_loc.size() == field_loc.size(),
      RapidJSONUtils::getJsonParseErrorStr(
          ops_loc.isValid() ? ops_loc.getValueRef() : obj_loc.getValueRef(),
          "Aggregator transform object must contain an \"" +
              std::string(JSONSchema_v1::Xform::kOpsProp) +
              "\" property and it must be an array of strings with the "
              "same number of elements as the \"" +
              std::string(JSONSchema_v1::Xform::kFieldProp) + "\" property."));

  const auto as_loc = obj_loc.getMember(JSONSchema_v1::Xform::kAsProp);
  RUNTIME_EX_ASSERT(
      as_loc.isValid() && as_loc.isArray() && as_loc.size() == field_loc.size(),
      RapidJSONUtils::getJsonParseErrorStr(
          as_loc.isValid() ? as_loc.getValueRef() : obj_loc.getValueRef(),
          "Aggregator transform object must contain an \"" +
              std::string(std::string(JSONSchema_v1::Xform::kAsProp)) +
              "\" property and it must be an array of strings with the "
              "same number of elements as the \"" +
              std::string(JSONSchema_v1::Xform::kFieldProp) + "\" property."));

  // TODO(croot): have a setting to switch between interleaved/sequential buffer
  // layouts?
  // clear out existing outputs
  _ops.clear();
  _tmpops.clear();
  _outputs.clear();

  std::vector<QueryDataLayout::AliasInfo> attrInfo;
  std::shared_ptr<std::unordered_set<std::string>> visitedInputs(
      new std::unordered_set<std::string>());
  for (size_t i = 0; i < field_loc.size(); ++i) {
    const auto field_item_loc = field_loc[i];
    RUNTIME_EX_ASSERT(
        field_item_loc.isString(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getRenderSession(),
            field_item_loc.getValueRef(),
            "The value of index " + std::to_string(i) + " in the \"" +
                std::string(JSONSchema_v1::Xform::kFieldProp) +
                "\" array has the value " +
                RapidJSONUtils::getObjAsString(field_item_loc.getValueRef()) +
                " which is not a string. All elements of the \"" +
                std::string(JSONSchema_v1::Xform::kFieldProp) +
                "\" property array must be strings referencing columns in the data "
                "source. The available columns are " +
                to_string(_dataPtr->getAllAttrNames())));

    const auto colName = std::string(field_item_loc.getString());
    const bool attrExistsInData = _dataPtr->hasAttribute(colName);
    QueryDataLayoutShPtr distribAggLayout =
        (!attrExistsInData && (_ctx->isAggregatorRender() || _ctx->isLeafRender())
             ? getDataLayoutForAttribute(_dataPtr, colName)
             : nullptr);
    RUNTIME_EX_ASSERT(
        attrExistsInData || distribAggLayout,
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getRenderSession(),
            field_item_loc.getValueRef(),
            "The column \"" + colName + "\" specified at index " + std::to_string(i) +
                " in the \"" + std::string(JSONSchema_v1::Xform::kFieldProp) +
                "\" property array does not exist in the data source. The "
                "available columns are " +
                to_string(_dataPtr->getAllAttrNames())));

    const auto ops_item_loc = ops_loc[i];
    bool isObjDefinedOp = ops_item_loc.isObject();
    OpType opType;
    std::string serializedOp;
    try {
      std::tie(opType, serializedOp) =
          XformOp::getOpTypeAndSerializeOperatorFromJSONObj(ops_item_loc);
    } catch (std::runtime_error& err) {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          ops_item_loc.getValueRef(),
          "Error parsing the value of index " + std::to_string(i) + " in the \"" +
              std::string(JSONSchema_v1::Xform::kOpsProp) + "\" array. " + err.what()));
    }

    RUNTIME_EX_ASSERT(
        isAggOpType(opType),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getRenderSession(),
            ops_item_loc.getValueRef(),
            "The value of index " + std::to_string(i) + " in the \"" +
                std::string(JSONSchema_v1::Xform::kOpsProp) + "\" array has the value " +
                RapidJSONUtils::getObjAsString(ops_item_loc.getValueRef()) +
                " but it is not an aggregation operator. It must be one of the "
                "strings: " +
                getAggOpsAsStr() + "."));

    const auto as_item_loc = as_loc[i];
    RUNTIME_EX_ASSERT(
        as_item_loc.isString(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getRenderSession(),
            as_item_loc.getValueRef(),
            "The value of index " + std::to_string(i) + " in the \"" +
                std::string(JSONSchema_v1::Xform::kAsProp) + "\" array has the value " +
                RapidJSONUtils::getObjAsString(as_item_loc.getValueRef()) +
                " which is not a string. All elements of the \"" +
                std::string(JSONSchema_v1::Xform::kAsProp) +
                "\" property array must be unique strings."));

    auto outitr = _outputs.find(makeLowerCase(as_item_loc.getString()));
    RUNTIME_EX_ASSERT(
        outitr == _outputs.end(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getRenderSession(),
            as_item_loc.getValueRef(),
            "The value of index " + std::to_string(i) + " in the \"" +
                std::string(JSONSchema_v1::Xform::kAsProp) + "\" array with the value\"" +
                RapidJSONUtils::getObjAsString(as_item_loc.getValueRef()) +
                "\" is a duplicate of the element at index " +
                std::to_string(outitr->second.first) + ". All elements of the \"" +
                std::string(JSONSchema_v1::Xform::kAsProp) +
                "\" property array must be unique strings."));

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
                  new AggQuantileOp(ptr, inputinfo, visitedInputs, ops_item_loc));
            } else {
              opinsert = operatorNameTypeMap.emplace(
                  new AggQuantileOp(ptr, inputinfo, visitedInputs, 2, false));
            }
            break;
          case OpType::QUANTILE:
            if (isObjDefinedOp) {
              opinsert = operatorNameTypeMap.emplace(
                  new AggQuantileOp(ptr, inputinfo, visitedInputs, ops_item_loc));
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
            _ctx->getRenderSession(),
            obj_loc.getValueRef(),
            "The column \"" + colName + "\" specified at index " + std::to_string(i) +
                " in the \"" + std::string(JSONSchema_v1::Xform::kFieldProp) +
                "\" property array is not valid. " + err.what()));
      }
      CHECK(opinsert.second);
      opmapItr = opinsert.first;
    }
    auto insert = _outputs.insert(std::make_pair(std::string(as_item_loc.getString()),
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
