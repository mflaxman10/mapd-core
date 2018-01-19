#include "BaseXform.h"
#include "../../QueryDataLayout.h"

namespace QueryRenderer {

void BaseXform::initialize(const XformShPtr& ptr, const rapidjson::Value& obj, const rapidjson::Pointer& objPath) {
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

QueryBufferWkPtr BaseXform::getAttributeDataBuffer(const GpuId& gpuId, const std::string& attrName) {
  CHECK(false) << "To be implemented";
  return QueryBufferWkPtr();
}

std::map<GpuId, QueryBufferWkPtr> BaseXform::getAttributeDataBuffers(const std::string& attrName) {
  CHECK(false) << "To be implemented";
  return {};
}

QueryDataType BaseXform::getAttributeType(const std::string& attrName) {
  CHECK(_dataLayoutPtr);
  return convertToQueryDataType(_dataLayoutPtr->getAttrSQLTypeInfo(attrName));
}

::Rendering::GL::Resources::GLBufferAttrType BaseXform::getAttributeGLType(const std::string& attrName) {
  CHECK(_dataLayoutPtr);
  return _dataLayoutPtr->getBufferLayout()->getAttributeType(attrName);
}

::Rendering::GL::Resources::GLBufferLayoutShPtr BaseXform::getAttributeGLDataLayout(const std::string& attrName) {
  RUNTIME_EX_ASSERT(_dataLayoutPtr,
                    std::string(*this) + ": Cannot get the layout for attribute \"" + attrName +
                        "\". The xform data table has no data.");

  RUNTIME_EX_ASSERT(_dataLayoutPtr->hasAttribute(attrName),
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

std::string BaseXform::getSourceDataTableName() const {
  CHECK(_dataPtr);
  auto currDataPtr = _dataPtr.get();

  while (currDataPtr) {
    auto dataJSONPtr = dynamic_cast<const BaseQueryDataTableJSON*>(currDataPtr);
    if (dataJSONPtr) {
      return dataJSONPtr->getName();
    }
    auto xformJSONPtr = dynamic_cast<const BaseXform*>(currDataPtr);
    CHECK(xformJSONPtr);
    currDataPtr = xformJSONPtr->_dataPtr.get();
  }
  CHECK(false);
  return "";
}

void BaseXform::_markAggOpsDirtyAfterRenderStep(const std::string& evaluatorName) {
  CHECK(_dataPtr);
  auto currDataPtr = _dataPtr.get();

  while (currDataPtr) {
    auto dataJSONPtr = dynamic_cast<BaseQueryDataTableJSON*>(currDataPtr);
    if (dataJSONPtr) {
      break;
    }

    auto xformJSONPtr = dynamic_cast<BaseXform*>(currDataPtr);
    CHECK(xformJSONPtr);
    xformJSONPtr->_markAggOpsDirtyAfterRenderStepInternal(evaluatorName);

    currDataPtr = xformJSONPtr->_dataPtr.get();
  }

  _markAggOpsDirtyAfterRenderStepInternal(evaluatorName);
}

}  // namespace QueryRenderer
