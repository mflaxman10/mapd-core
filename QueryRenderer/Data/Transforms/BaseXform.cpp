#include "BaseXform.h"
#include "../../QueryDataLayout.h"

namespace QueryRenderer {

void BaseXform::initialize(const XformShPtr& ptr,
                           const rapidjson::Value& obj,
                           const rapidjson::Pointer& objPath) {
  CHECK(ptr.get() == this);
  _initialize(ptr, obj, objPath);
  _initialized = true;
}

bool BaseXform::hasAttribute(const std::string& attrName) const {
  CHECK(_dataLayoutPtr);
  return _dataLayoutPtr->hasAttribute(attrName);
}

std::set<std::string> BaseXform::getAllAttrNames() const {
  CHECK(_dataLayoutPtr);
  auto attrvec = _dataLayoutPtr->getAllAttrNames();
  return std::set<std::string>(attrvec.begin(), attrvec.end());
}

QueryBufferWkPtr BaseXform::getAttributeDataBuffer(const GpuId& gpuId,
                                                   const std::string& attrName) {
  CHECK(false) << "To be implemented";
  return QueryBufferWkPtr();
}

std::map<GpuId, QueryBufferWkPtr> BaseXform::getAttributeDataBuffers(
    const std::string& attrName) {
  CHECK(false) << "To be implemented";
  return {};
}

SQLTypeInfo BaseXform::getAttributeTypeInfo(const std::string& attrName) const {
  CHECK(_dataLayoutPtr);
  return _dataLayoutPtr->getAttrSQLTypeInfo(attrName);
}

QueryDataType BaseXform::getAttributeType(const std::string& attrName) const {
  CHECK(_dataLayoutPtr);
  return convertToQueryDataType(_dataLayoutPtr->getAttrSQLTypeInfo(attrName));
}

::Rendering::GL::Resources::GLBufferAttrType BaseXform::getAttributeGLType(
    const std::string& attrName) const {
  CHECK(_dataLayoutPtr);
  return _dataLayoutPtr->getBufferLayout()->getAttributeType(attrName);
}

::Rendering::GL::Resources::GLBufferLayoutShPtr BaseXform::getAttributeGLDataLayout(
    const std::string& attrName) {
  RUNTIME_EX_ASSERT(_dataLayoutPtr,
                    std::string(*this) + ": Cannot get the layout for attribute \"" +
                        attrName + "\". The xform data table has no data.");

  RUNTIME_EX_ASSERT(
      _dataLayoutPtr->hasAttribute(attrName),
      std::string(*this) + ": The attribute \"" + attrName +
          "\" does not exist in the xform data table. Cannot get a layout.");

  return _dataLayoutPtr->getBufferLayout();
}

std::set<GpuId> BaseXform::getUsedGpuIds() const {
  CHECK(false) << "To be implemented";
  return {};
}

bool BaseXform::_initGpuResources(const RootCacheShPtr& qrmPerGpuDataPtr) {
  CHECK(false) << "To be implemented";
  return false;
}

void BaseXform::_iterateThruXformHierarchy(
    const QueryDataTableShPtr& dataPtr,
    std::function<void(const BaseQueryDataTableJSON*)> reachedHeadNodeCB,
    std::function<void(BaseXform*)> reachedXformNodeCB) {
  CHECK(dataPtr);
  auto currDataPtr = dataPtr.get();

  while (currDataPtr) {
    auto dataJSONPtr = dynamic_cast<const BaseQueryDataTableJSON*>(currDataPtr);
    if (dataJSONPtr) {
      if (reachedHeadNodeCB) {
        reachedHeadNodeCB(dataJSONPtr);
      }
      break;
    }
    auto xformJSONPtr = dynamic_cast<BaseXform*>(currDataPtr);
    CHECK(xformJSONPtr);
    if (reachedXformNodeCB) {
      reachedXformNodeCB(xformJSONPtr);
    }
    currDataPtr = xformJSONPtr->_dataPtr.get();
  }
}

std::string BaseXform::getSourceDataTableName() const {
  std::string rtn;
  _iterateThruXformHierarchy(
      _dataPtr,
      [&rtn](const auto dataJsonPtr) { rtn = dataJsonPtr->getName(); },
      nullptr);
  CHECK(rtn.size() != 0);
  return rtn;
}

void BaseXform::_markAggOpsDirtyAfterRenderStep(const std::string& evaluatorName) {
  _iterateThruXformHierarchy(
      _dataPtr, nullptr, [&evaluatorName](const auto xformJSONPtr) {
        xformJSONPtr->_markAggOpsDirtyAfterRenderStepInternal(evaluatorName);
      });
  _markAggOpsDirtyAfterRenderStepInternal(evaluatorName);
}

void BaseXform::_clearNonPublicFacingOpDataAfterVegaUpdate() {
  _iterateThruXformHierarchy(_dataPtr, nullptr, [](const auto xformJSONPtr) {
    xformJSONPtr->_clearNonPublicFacingOpDataAfterVegaUpdateInternal();
  });
  _clearNonPublicFacingOpDataAfterVegaUpdateInternal();
}

}  // namespace QueryRenderer
