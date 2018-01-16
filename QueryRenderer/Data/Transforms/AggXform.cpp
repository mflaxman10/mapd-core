#include "AggXform.h"
#include "../Utils.h"
#include "../../Utils/RapidJSONUtils.h"
#include "../../Utils/StringUtils.h"
#include "../../QueryRendererContext.h"
#include <Rendering/Renderer/GL/Resources/GLBufferLayout.h>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLInterleavedBufferLayout;
using ::Rendering::GL::Resources::GLInterleavedBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLBufferAttrType;

namespace {

GLBufferAttrType getFloatingPtEquivType(const GLBufferAttrType intype) {
  switch (intype) {
    case GLBufferAttrType::INT:
    case GLBufferAttrType::UINT:
    case GLBufferAttrType::FLOAT:
      return GLBufferAttrType::FLOAT;
    case GLBufferAttrType::INT64:
    case GLBufferAttrType::UINT64:
    case GLBufferAttrType::DOUBLE:
      return GLBufferAttrType::DOUBLE;
    default:
      THROW_RUNTIME_EX("Converting the GL type " + to_string(intype) + " to a floating point type is not supported.");
  }
}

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

AggXform::AggXform(const QueryRendererContextShPtr& ctx, const QueryDataTableShPtr& dataPtr)
    : BaseXform(ctx, dataPtr) {}

void AggXform::_initialize(const XformShPtr& ptr, const rapidjson::Value& obj, const rapidjson::Pointer& objPath) {
  _initFromJSONObj(ptr, obj, objPath);
}

bool AggXform::hasOutput(const std::string& output) const {
  return _outputs.find(output) != _outputs.end();
}

const XformOpShPtr AggXform::getOutputOp(const std::string& output) const {
  auto itr = _outputs.find(output);
  RUNTIME_EX_ASSERT(itr != _outputs.end(), std::string(*this) + ": Transform does not have output \"" + output + "\".");
  return itr->second.second;
}

std::set<std::string> AggXform::getAllOutputNames() const {
  std::set<std::string> rtn;
  std::transform(
      _outputs.begin(), _outputs.end(), std::inserter(rtn, rtn.begin()), [](const auto& item) { return item.first; });
  return rtn;
}

AggXform::operator std::string() const {
  std::vector<std::string> outputstrs;
  std::transform(
      _outputs.begin(), _outputs.end(), std::back_inserter(outputstrs), [](const auto& item) { return item.first; });
  return "[" + _printInfo() + ", outputs: " + to_string(outputstrs) + "]";
}

void AggXform::_initFromJSONObj(const XformShPtr& ptr, const rapidjson::Value& obj, const rapidjson::Pointer& objPath) {
  CHECK(_dataPtr);
  RUNTIME_EX_ASSERT(isBaseDataTableType(_dataPtr->getType()),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        obj,
                        "Aggregator transform objects only support aggregation on input data of one of these types " +
                            getBaseDataTableTypesAsStr() + ". The input data table is of type " +
                            to_string(_dataPtr->getType()) + "."));

  auto jsonDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
  CHECK(jsonDataPtr);

  rapidjson::Value::ConstMemberIterator fieldItr, opsItr, asItr;
  const std::string fieldProp = "fields", opsProp = "ops", asProp = "as";
  RUNTIME_EX_ASSERT((fieldItr = obj.FindMember(fieldProp.c_str())) != obj.MemberEnd() && fieldItr->value.IsArray(),
                    RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                                         obj,
                                                         "Aggregator transform object must contain a \"" + fieldProp +
                                                             "\" property and it must be an array of strings."));

  RUNTIME_EX_ASSERT(
      (opsItr = obj.FindMember(opsProp.c_str())) != obj.MemberEnd() && opsItr->value.IsArray() &&
          opsItr->value.Size() == fieldItr->value.Size(),
      RapidJSONUtils::getJsonParseErrorStr(
          obj,
          "Aggregator transform object must contain an \"" + opsProp +
              "\" property and it must be an array of strings with the same number of elements as the \"" + fieldProp +
              "\" property."));

  RUNTIME_EX_ASSERT(
      (asItr = obj.FindMember(asProp.c_str())) != obj.MemberEnd() && asItr->value.IsArray() &&
          asItr->value.Size() == fieldItr->value.Size(),
      RapidJSONUtils::getJsonParseErrorStr(
          obj,
          "Aggregator transform object must contain an \"" + asProp +
              "\" property and it must be an array of strings with the same number of elements as the \"" + fieldProp +
              "\" property."));

  const auto &fieldArray = fieldItr->value, &opsArray = opsItr->value, &asArray = asItr->value;

  // TODO(croot): have a setting to switch between interleaved/sequential buffer
  // layouts?
  GLInterleavedBufferLayoutShPtr dataLayoutPtr(
      new GLInterleavedBufferLayout(_ctx->getRootGpuCache()->supportedExtensions));

  auto floatptcheck = [this, &fieldItr, &fieldProp](
      const std::string& colName, const int colIndex, const GLBufferAttrType attrType) {
    try {
      return getFloatingPtEquivType(attrType);
    } catch (::Rendering::RenderError& err) {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(),
          fieldItr->value,
          "The column \"" + colName + "\" specified at index " + std::to_string(colIndex) + " in the \"" + fieldProp +
              "\" array is of type " + ::Rendering::GL::Resources::to_string(attrType) +
              " which cannot be converted to a floating-point type for calculating averages."));
    }
    return GLBufferAttrType::FLOAT;
  };

  // clear out existing outputs
  _ops.clear();
  _tmpops.clear();
  _outputs.clear();
  std::shared_ptr<std::unordered_set<std::string>> visitedInputs(new std::unordered_set<std::string>());
  for (int i = 0; i < static_cast<int>(fieldArray.Size()); ++i) {
    RUNTIME_EX_ASSERT(
        fieldArray[i].IsString(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            fieldItr->value,
            "The value of index " + std::to_string(i) + " in the \"" + fieldProp + "\" array has the value " +
                RapidJSONUtils::getObjAsString(fieldArray[i]) + " which is not a string. All elements of the \"" +
                fieldProp +
                "\" property array must be strings referencing columns in the data source. The available columns are " +
                to_string(_dataPtr->getAllAttrNames())));

    auto colName = std::string(fieldArray[i].GetString());
    bool attrExistsInData = _dataPtr->hasAttribute(colName);
    QueryDataLayoutShPtr aggLayout = (!attrExistsInData && (_ctx->isAggregatorRender() || _ctx->isLeafRender())
                                          ? getDataLayoutForAttribute(_dataPtr, colName)
                                          : nullptr);
    RUNTIME_EX_ASSERT(
        _dataPtr->hasAttribute(colName) || aggLayout,
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            fieldItr->value,
            "The column \"" + colName + "\" specified at index " + std::to_string(i) + " in the \"" + fieldProp +
                "\" property array does not exist in the data source. The available columns are " +
                to_string(_dataPtr->getAllAttrNames())));

    auto attrType = (attrExistsInData ? _dataPtr->getAttributeGLType(colName)
                                      : aggLayout->getBufferLayout()->getAttributeType(colName));
    RUNTIME_EX_ASSERT(
        attrType == GLBufferAttrType::UINT || attrType == GLBufferAttrType::INT ||
            attrType == GLBufferAttrType::FLOAT || attrType == GLBufferAttrType::DOUBLE ||
            attrType == GLBufferAttrType::UINT64 || attrType == GLBufferAttrType::INT64,
        RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                             fieldItr->value,
                                             "The column \"" + colName + "\" specified at index " + std::to_string(i) +
                                                 " in the \"" + fieldProp + "\" property array is of type " +
                                                 ::Rendering::GL::Resources::to_string(attrType) +
                                                 ". Only single-value types are currently supported in transforms."));

    RUNTIME_EX_ASSERT(
        opsArray[i].IsString(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            opsItr->value,
            "The value of index " + std::to_string(i) + " in the \"" + opsProp + "\" array has the value " +
                RapidJSONUtils::getObjAsString(opsArray[i]) + " which is not a string. All elements of the \"" +
                opsProp + "\" property array must be one of the strings: " + getAggOpsAsStr() + "."));

    auto whichOp = convertStringToOpTypeEnum(opsArray[i].GetString());
    RUNTIME_EX_ASSERT(whichOp >= 0,
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          opsItr->value,
                          "The value of index " + std::to_string(i) + " in the \"" + opsProp +
                              "\" array has the value " + RapidJSONUtils::getObjAsString(opsArray[i]) +
                              " but must be one of the strings: " + getAggOpsAsStr() + "."));

    auto opType = static_cast<OpType>(whichOp);
    RUNTIME_EX_ASSERT(
        isAggOpType(opType),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            opsItr->value,
            "The value of index " + std::to_string(i) + " in the \"" + opsProp + "\" array has the value " +
                RapidJSONUtils::getObjAsString(opsArray[i]) +
                " but it is not an aggregation operator. It must be one of the strings: " + getAggOpsAsStr() + "."));

    RUNTIME_EX_ASSERT(
        asArray[i].IsString(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            asItr->value,
            "The value of index " + std::to_string(i) + " in the \"" + asProp + "\" array has the value " +
                RapidJSONUtils::getObjAsString(asArray[i]) + " which is not a string. All elements of the \"" + asProp +
                "\" property array must be unique strings."));

    auto outitr = _outputs.find(makeLowerCase(asArray[i].GetString()));
    RUNTIME_EX_ASSERT(outitr == _outputs.end(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          asItr->value,
                          "The value of index " + std::to_string(i) + " in the \"" + asProp +
                              "\" array with the value\"" + RapidJSONUtils::getObjAsString(asArray[i]) +
                              "\" is a duplicate of the element at index " + std::to_string(outitr->second.first) +
                              ". All elements of the \"" + asProp + "\" property array must be unique strings."));

    auto attrDataLayout = _dataPtr->getAttributeGLDataLayout(colName);
    CHECK(attrDataLayout);

    auto& operatorNameTypeMap = _ops.get<OpByNameAndType>();
    auto opmapItr = operatorNameTypeMap.find(std::make_tuple(colName, opType));
    if (opmapItr == operatorNameTypeMap.end()) {
      std::pair<OperatorMap_by_NameAndType::iterator, bool> opinsert;
      try {
        switch (opType) {
          case OpType::COUNT:
            opinsert = operatorNameTypeMap.emplace(new AggCountOp(ptr, colName, attrDataLayout, visitedInputs));
            break;
          case OpType::COUNT_VALID:
            opinsert = operatorNameTypeMap.emplace(new AggValidOp(ptr, colName, attrDataLayout, visitedInputs));
            break;
          case OpType::COUNT_MISSING:
            opinsert = operatorNameTypeMap.emplace(new AggMissingOp(ptr, colName, attrDataLayout, visitedInputs));
            break;
          case OpType::MIN:
            opinsert = operatorNameTypeMap.emplace(new AggMinOp(ptr, colName, attrDataLayout, visitedInputs));
            break;
          case OpType::MAX:
            opinsert = operatorNameTypeMap.emplace(new AggMaxOp(ptr, colName, attrDataLayout, visitedInputs));
            break;
          case OpType::SUM:
            opinsert = operatorNameTypeMap.emplace(new AggSumOp(ptr, colName, attrDataLayout, visitedInputs));
            break;
          case OpType::AVG: {
            attrType = floatptcheck(colName, i, attrType);
            opinsert = operatorNameTypeMap.emplace(new AggAvgOp(ptr, colName, attrDataLayout, visitedInputs));
          } break;
          case OpType::VARIANCE: {
            attrType = floatptcheck(colName, i, attrType);
            opinsert = operatorNameTypeMap.emplace(new AggVarianceOp(ptr, colName, attrDataLayout, visitedInputs));
          } break;
          case OpType::VARIANCEP: {
            attrType = floatptcheck(colName, i, attrType);
            opinsert = operatorNameTypeMap.emplace(new AggVariancePOp(ptr, colName, attrDataLayout, visitedInputs));
          } break;
          case OpType::STDDEV: {
            attrType = floatptcheck(colName, i, attrType);
            opinsert = operatorNameTypeMap.emplace(new AggStdDevOp(ptr, colName, attrDataLayout, visitedInputs));
          } break;
          case OpType::STDDEVP: {
            attrType = floatptcheck(colName, i, attrType);
            opinsert = operatorNameTypeMap.emplace(new AggStdDevPOp(ptr, colName, attrDataLayout, visitedInputs));
          } break;
          case OpType::NON_CLIENT_FACING_SEPARATOR:
          case OpType::SQDIFFSUM:
          case OpType::FORMULA:
          case OpType::MAX_OP_TYPE:
            CHECK(false);
        }
      } catch (std::runtime_error& err) {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                                              obj,
                                                              "The column \"" + colName + "\" specified at index " +
                                                                  std::to_string(i) + " in the \"" + fieldProp +
                                                                  "\" property array is not valid. " + err.what()));
      }
      CHECK(opinsert.second);
      opmapItr = opinsert.first;
    }
    auto insert = _outputs.insert(std::make_pair(std::string(asArray[i].GetString()), std::make_pair(i, *opmapItr)));
    CHECK(insert.second);
    dataLayoutPtr->addAttribute(insert.first->first, attrType);
  }

  // update ops with dependencies that are being asked to be evaluated by the user
  // to avoid duplicating calculations
  auto& opNameTypeMap = _ops.get<OpByNameAndType>();
  auto& tmpOpNameTypeMap = _tmpops.get<OpByNameAndType>();
  for (auto& item : opNameTypeMap) {
    buildAggDependencyGraph(opNameTypeMap, tmpOpNameTypeMap, item);
  }

  _dataLayoutPtr = dataLayoutPtr;
}

void AggXform::_markAggOpsDirtyAfterRenderStepInternal(const std::string& evaluatorName) {
  const auto& aggMap = _ctx->getAggDataMapRef(false);

  auto& opNameTypeMap = _ops.get<OpByNameAndType>();
  auto& tmpOpNameTypeMap = _tmpops.get<OpByNameAndType>();
  try {
    auto& tablemap = aggMap.at(evaluatorName);
    auto& attrmap = tablemap.at(getSourceDataTableName());
    for (auto& attr_item : attrmap) {
      for (auto& op_item : attr_item.second) {
        auto key = std::make_tuple(attr_item.first, static_cast<OpType>(op_item.first));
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

}  // namespace QueryRenderer
