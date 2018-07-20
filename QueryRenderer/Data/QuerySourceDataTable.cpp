#include "QuerySourceDataTable.h"
#include "../QueryRendererContext.h"
#include "Transforms/BaseXform.h"
#include "Transforms/Utils.h"

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLBufferAttrType;
using ::Rendering::GL::Resources::GLBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLInterleavedBufferLayout;
using ::Rendering::GL::Resources::GLInterleavedBufferLayoutShPtr;

const std::string QuerySourceDataTable::xformProp = "transform";

QuerySourceDataTable::QuerySourceDataTable(const QueryRendererContextShPtr& ctx,
                                           const std::string& name,
                                           const rapidjson::Value& obj,
                                           const rapidjson::Pointer& objPath)
    : BaseQueryDataTable(QueryDataTableType::SOURCED, QueryDataTableBaseType::BASIC_VBO)
    , BaseQueryDataTableJSON(ctx, name, obj, objPath)
    , _dataRefSubscriptionId(0)
    , _justUpdated(false) {
  _updateFromJSONObj(obj, objPath);
}

QuerySourceDataTable::~QuerySourceDataTable() {
  _unsubscribeFromDataEvent();
}

void QuerySourceDataTable::_markForDeletion() {
  _unsubscribeFromDataEvent();
}

bool QuerySourceDataTable::hasData() const {
  CHECK(false) << "to be implemented";
  return false;
}

int QuerySourceDataTable::numRows(const GpuId& gpuId) {
  CHECK(false) << "to be implemented";
  return 0;
}

bool QuerySourceDataTable::hasAttribute(const std::string& attrName) const {
  CHECK(_xformPtr);
  return _xformPtr->hasAttribute(attrName);
}

std::set<std::string> QuerySourceDataTable::getAllAttrNames() const {
  CHECK(false) << "to be implemented";
  return {};
}

QueryBufferWkPtr QuerySourceDataTable::getAttributeDataBuffer(
    const GpuId& gpuId,
    const std::string& attrName) {
  CHECK(false) << "to be implemented";
  return QueryBufferWkPtr();
}

std::map<GpuId, QueryBufferWkPtr> QuerySourceDataTable::getAttributeDataBuffers(
    const std::string& attrName) {
  CHECK(false) << "to be implemented";
  return {};
}

SQLTypeInfo QuerySourceDataTable::getAttributeTypeInfo(
    const std::string& attrName) const {
  CHECK(_xformPtr);
  return _xformPtr->getAttributeTypeInfo(attrName);
}

QueryDataType QuerySourceDataTable::getAttributeType(const std::string& attrName) const {
  CHECK(_xformPtr);
  return _xformPtr->getAttributeType(attrName);
}

GLBufferAttrType QuerySourceDataTable::getAttributeGLType(
    const std::string& attrName) const {
  CHECK(_xformPtr);
  return _xformPtr->getAttributeGLType(attrName);
}

GLBufferLayoutShPtr QuerySourceDataTable::getAttributeGLDataLayout(
    const std::string& attrName) {
  CHECK(_xformPtr);
  return _xformPtr->getAttributeGLDataLayout(attrName);
}

std::set<GpuId> QuerySourceDataTable::getUsedGpuIds() const {
  CHECK(false) << "to be implemented";
  return {};
}

std::string QuerySourceDataTable::getSourceTableName() const {
  auto jsonDataPtr = dynamic_cast<const BaseQueryDataTableJSON*>(_dataPtr.get());
  CHECK(jsonDataPtr);
  return jsonDataPtr->getName();
}

OpType QuerySourceDataTable::getAttributeOpType(const std::string& attrName) const {
  CHECK(_xformPtr);
  RUNTIME_EX_ASSERT(hasAttribute(attrName),
                    std::string(*this) + ": output \"" + attrName +
                        "\" does not exist. Cannot get op type.");

  auto op = _xformPtr->getOutputOp(attrName);
  CHECK(op);
  return op->getOpType();
}

bool QuerySourceDataTable::isVectorAttribute(const std::string& attrName) const {
  CHECK(_xformPtr);
  RUNTIME_EX_ASSERT(hasAttribute(attrName),
                    std::string(*this) + ": output \"" + attrName +
                        "\" does not exist. Cannot check whether output is an array.");
  auto op = _xformPtr->getOutputOp(attrName);
  CHECK(op);
  return op->isVectorOp();
}

QuerySourceDataTable::operator std::string() const {
  auto jsonDataPtr = dynamic_cast<const BaseQueryDataTableJSON*>(_dataPtr.get());
  CHECK(jsonDataPtr);
  return BaseQueryDataTable::_printInfo() +
         ", input data table: " + std::string(*jsonDataPtr);
}

std::string QuerySourceDataTable::_printInfo(bool useClassSuffix) const {
  CHECK(false) << "to be implemented";
  return "";
}

bool QuerySourceDataTable::_isInternalCacheUpToDate() {
  return true;  // noop, we are not maintaining an internal cache in any way that could be
                // affected by an unchanging vega
}

void QuerySourceDataTable::_subscribeToDataEvent(const QueryDataTableShPtr& dataPtr) {
  CHECK(!_dataPtr);
  CHECK_EQ(_dataRefSubscriptionId, 0);
  _dataPtr = dataPtr;
  // setup callbacks for data updates
  auto dataJSONPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataPtr);
  CHECK(dataJSONPtr);
  auto cb = std::bind(&QuerySourceDataTable::_dataRefUpdateCB,
                      this,
                      std::placeholders::_1,
                      std::placeholders::_2);
  _dataRefSubscriptionId = _ctx->subscribeToRefEvent(RefEventType::ALL, dataJSONPtr, cb);
}

void QuerySourceDataTable::_unsubscribeFromDataEvent() {
  if (_dataPtr && _dataRefSubscriptionId) {
    auto dataJSONPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
    CHECK(dataJSONPtr);
    _ctx->unsubscribeFromRefEvent(RefEventType::ALL, dataJSONPtr, _dataRefSubscriptionId);
    _dataRefSubscriptionId = 0;
    _dataPtr = nullptr;
  }
}

void QuerySourceDataTable::_dataRefUpdateCB(RefEventType refEventType,
                                            const RefObjShPtr& refObjPtr) {
  auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTable>(refObjPtr);
  CHECK(dataPtr);
  switch (refEventType) {
    case RefEventType::UPDATE:
      CHECK(dataPtr == _dataPtr);
    // pass thru to the REPLACE code
    case RefEventType::REPLACE: {
      if (_justUpdated) {
        return;
      }
      CHECK(_jsonPath.IsValid());
      auto xformPath = _jsonPath.Append(xformProp.c_str(), xformProp.length());
      auto dataObj = _ctx->getJSONObj(xformPath);
      CHECK(dataObj) << "Invalid path: " << RapidJSONUtils::getPointerPath(xformPath);
      _xformPtr = createTransform(_ctx, _dataPtr, *dataObj, xformPath);
      _ctx->fireRefEvent(RefEventType::UPDATE, this);
    } break;
    case RefEventType::REMOVE:
      THROW_RUNTIME_EX(
          std::string(*this) + ": Error, data table " + refObjPtr->getName() +
          " has been removed but is still being referenced by this source data.")
      break;
    default:
      THROW_RUNTIME_EX(std::string(*this) + ": Ref event type: " +
                       std::to_string(static_cast<int>(refEventType)) +
                       " isn't currently supported for source data reference updates.");
      break;
  }
}

void QuerySourceDataTable::_updateFromJSONObj(const rapidjson::Value& obj,
                                              const rapidjson::Pointer& objPath,
                                              const bool force) {
  rapidjson::Value::ConstMemberIterator itr;

  const std::string srcProp = "source";
  RUNTIME_EX_ASSERT(
      (itr = obj.FindMember(srcProp.c_str())) != obj.MemberEnd() && itr->value.IsString(),
      RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                           obj,
                                           "Source data object \"" + _name +
                                               "\" must contain an \"" + srcProp +
                                               "\" property and it must be a string"));

  auto sourceName = std::string(itr->value.GetString());
  _justUpdated = false;
  auto dataPtrJsonPath = objPath.Append(sourceName.c_str(), sourceName.length());
  if (!_ctx->isJSONCacheUpToDate(dataPtrJsonPath, itr->value)) {
    auto dataPtr = _ctx->getDataTable(sourceName);

    RUNTIME_EX_ASSERT(
        dataPtr,
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            obj,
            "Source data reference \"" + sourceName + "\" does not exist in the vega."));

    if (dataPtr != _dataPtr) {
      _unsubscribeFromDataEvent();
      _subscribeToDataEvent(dataPtr);
    }
    _justUpdated = true;
  }

  CHECK(_dataPtr);
  auto jsonDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
  CHECK(jsonDataPtr);

  RUNTIME_EX_ASSERT((itr = obj.FindMember(xformProp.c_str())) != obj.MemberEnd() &&
                        itr->value.IsArray(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        obj,
                        "Source data object \"" + _name + "\" must contain a \"" +
                            xformProp + "\" property and it must be an array."));

  _xformPtr = createTransform(
      _ctx, _dataPtr, itr->value, objPath.Append(xformProp.c_str(), xformProp.length()));
}

bool QuerySourceDataTable::_initGpuResources(const RootCacheShPtr& qrmPerGpuDataPtr) {
  return false;  // noop. No additional gpu resources needed here
}

// specializations
template <>
std::vector<std::string> QuerySourceDataTable::getTypedVectorData<std::string>(
    const std::string& attr) const {
  CHECK(_xformPtr);
  auto rootCache = _ctx->getRootGpuCache();
  CHECK(rootCache);
  CudaMappedBuffers mappedBuffers(_ctx->getCudaMgr(), rootCache.get());

  RUNTIME_EX_ASSERT(_xformPtr->hasOutput(attr),
                    std::string(*this) + ": Cannot evaluate operator for output \"" +
                        attr + "\". The output does not exist.");

  auto opPtr = _xformPtr->getOutputOp(attr);
  CHECK(opPtr);
  RUNTIME_EX_ASSERT(opPtr->isVectorOp(),
                    std::string(*this) + ": Cannot evaluate operator for output \"" +
                        attr +
                        "\". The output is not an array. Only array outputs are "
                        "currently supported for evaluating to string.");

  auto evalResult = opPtr->evaluateVector<std::string>(_name, &mappedBuffers);
  LOG_IF(INFO, !evalResult.eval_finished)
      << "Distributed transform evaluation for output \"" << attr
      << "\" will be continued on the "
      << (_ctx->isAggregatorRender() ? "leaves" : "aggregator") << ".";
  return evalResult.vector;
}

}  // namespace QueryRenderer
