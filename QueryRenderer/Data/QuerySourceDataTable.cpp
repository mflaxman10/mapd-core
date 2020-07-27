#include "QuerySourceDataTable.h"
#include "../QueryRendererContext.h"
#include "Transforms/BaseXform.h"
#include "Transforms/Utils.h"
#include "Utils.h"

namespace QueryRenderer {

using ::GfxDriver::BufferAttrType;
using ::GfxDriver::BufferLayoutShPtr;
using ::GfxDriver::InterleavedBufferLayout;
using ::GfxDriver::InterleavedBufferLayoutShPtr;

QuerySourceDataTable::QuerySourceDataTable(QueryRendererContext& ctx,
                                           const std::string& name,
                                           const JSONLocation& json_loc)
    : BaseQueryDataTable(QueryDataTableType::SOURCED, QueryDataTableBaseType::BASIC_VBO)
    , BaseQueryDataTableJSON(ctx, name, json_loc) {
  _updateFromJSONObj(json_loc);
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

QueryLayoutBufferWkPtr QuerySourceDataTable::getAttributeDataBuffer(
    const GpuId& gpuId,
    const std::string& attrName) {
  CHECK(false) << "to be implemented";
  return QueryLayoutBufferWkPtr();
}

std::map<GpuId, QueryLayoutBufferWkPtr> QuerySourceDataTable::getAttributeDataBuffers(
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

BufferAttrType QuerySourceDataTable::getAttributeGLType(
    const std::string& attrName) const {
  CHECK(_xformPtr);
  return _xformPtr->getAttributeGLType(attrName);
}

BufferLayoutShPtr QuerySourceDataTable::getAttributeGLDataLayout(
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
                    createJSONRefError("Cannot get operator type for \"" + attrName +
                                       "\". Output does not exist."));

  auto op = _xformPtr->getOutputOp(attrName);
  CHECK(op);
  return op->getOpType();
}

bool QuerySourceDataTable::isVectorAttribute(const std::string& attrName) const {
  CHECK(_xformPtr);
  RUNTIME_EX_ASSERT(hasAttribute(attrName),
                    createJSONRefError("Cannot check whether \"" + attrName +
                                       "\" is an array. The output does not exist."));
  auto op = _xformPtr->getOutputOp(attrName);
  CHECK(op);
  return op->isVectorOp();
}

bool QuerySourceDataTable::_isInternalCacheUpToDate() {
  return true;  // noop, we are not maintaining an internal cache in any way that could be
                // affected by an unchanging vega
}

void QuerySourceDataTable::_updateFromJSONObj(const JSONLocation& json_loc,
                                              const bool force) {
  const auto source_loc = json_loc.getMember(JSONSchema_v1::Data::kSourceProp);
  RUNTIME_EX_ASSERT(source_loc.isValid() && source_loc.isString(),
                    RapidJSONUtils::createJsonParseError(
                        source_loc.isValid() ? source_loc : json_loc,
                        "Source data object \"" + _name + "\" must contain an \"" +
                            std::string(JSONSchema_v1::Data::kSourceProp) +
                            "\" property and it must be a string"));

  auto sourceName = std::string(source_loc.getString());
  if (!_ctx.isJSONCacheUpToDate(_jsonSourcePath, source_loc)) {
    _dataPtr = _ctx.getDataTable(sourceName);

    RUNTIME_EX_ASSERT(
        _dataPtr,
        RapidJSONUtils::createJsonParseError(
            source_loc,
            "Source data reference \"" + sourceName + "\" does not exist in the vega."));
  }
  _jsonSourcePath = source_loc.getPathRef();

  CHECK(_dataPtr);
  auto jsonDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
  CHECK(jsonDataPtr);

  const auto xform_loc = json_loc.getMember(JSONSchema_v1::Data::kTransformProp);
  RUNTIME_EX_ASSERT(xform_loc.isValid() && xform_loc.isArray(),
                    RapidJSONUtils::createJsonParseError(
                        xform_loc.isValid() ? xform_loc : json_loc,
                        "Source data object \"" + _name + "\" must contain a \"" +
                            std::string(JSONSchema_v1::Data::kTransformProp) +
                            "\" property and it must be an array."));

  if (_ctx.isAggregatorRender()) {
    // Be sure to clear out the cached distributed agg xform data on a data change
    _ctx.clearAggDataForEvaluator(_name);
  }
  _xformPtr = createTransform(_ctx, _dataPtr, xform_loc);
}

bool QuerySourceDataTable::_initGpuResources(const GlobalRenderContext& globalContext) {
  return false;  // noop. No additional gpu resources needed here
}

// specializations
template <>
std::vector<std::string> QuerySourceDataTable::getTypedVectorData<std::string>(
    const std::string& attr) const {
  CHECK(_xformPtr);
  ThrustInteropBufferMgr mappedBuffers(_ctx.getCudaMgr(), _ctx.getGlobalContext());

  RUNTIME_EX_ASSERT(_xformPtr->hasOutput(attr),
                    createJSONRefError("Cannot evaluate operator for \"" + attr +
                                       "\". The output does not exist."));

  auto opPtr = _xformPtr->getOutputOp(attr);
  CHECK(opPtr);
  RUNTIME_EX_ASSERT(
      opPtr->isVectorOp(),
      createJSONRefError("Cannot evaluate operator for \"" + attr +
                         "\". The output is not an array. Only array outputs are "
                         "currently supported for evaluating to string."));

  auto evalResult = opPtr->evaluateVector<std::string>(_name, &mappedBuffers);
  LOG_IF(INFO, !evalResult.eval_finished)
      << "Distributed transform evaluation for output \"" << attr
      << "\" will be continued on the "
      << (_ctx.isAggregatorRender() ? "leaves" : "aggregator") << ".";
  return evalResult.vector;
}

}  // namespace QueryRenderer
