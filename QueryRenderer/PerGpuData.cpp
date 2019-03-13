#include "PerGpuData.h"
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include "Rendering/DistributedRenderBufferCompositor.h"
#include "Rendering/QueryAccumTxPool.h"
#include "Rendering/QueryFramebuffer.h"
#include "Rendering/QueryIdMapPboPool.h"
#include "Rendering/QueryRenderCompositor.h"
#include "Rendering/QueryRenderSMAAPass.h"

namespace QueryRenderer {

RootPerGpuData::RootPerGpuData(::GfxDriver::DeviceContextUqPtr&& deviceContext,
                               ::GfxDriver::ShaderCompiler::ShaderManager& shaderMgr)
    : deviceContextPtr(std::move(deviceContext)), _shaderMgr(shaderMgr) {}

RootPerGpuData::~RootPerGpuData() {
  // need to make active to properly destroy gpu resources
  // TODO(croot): reset to previously active renderer?

  // TODO(scb): explictly null shared pointers so we can
  // bind and lock the context during shutdown
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(deviceContextPtr.get(), false);
}

GpuId RootPerGpuData::getGpuId() const {
  return getDeviceContext().getGpuId();
}

const ::GfxDriver::DeviceContext& RootPerGpuData::getDeviceContext() const {
  CHECK(deviceContextPtr);
  return *deviceContextPtr;
}

::GfxDriver::GL::GLResourceManager& RootPerGpuData::getResourceManager() const {
  return ::GfxDriver::GL::OpenGLContext::getGLFromDevice(*deviceContextPtr)
      ->getResourceManager();
}

void RootPerGpuData::resize(const uint32_t width,
                            const uint32_t height,
                            QueryRenderCompositor* compositorPtr,
                            DistributedRenderBufferCompositor* distCompPtr) {
  CHECK(msFramebufferPtr);

  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, true);

  const auto widthToUse = std::max(width, msFramebufferPtr->getWidth());
  const auto heightToUse = std::max(height, msFramebufferPtr->getHeight());

  // need to resize the compositor first
  if (compositorPtr && (compositorPtr->getWidth() < widthToUse ||
                        compositorPtr->getHeight() < heightToUse)) {
    const auto& deviceContext = compositorPtr->getDeviceContext();
    ctx_guard.activate(&deviceContext);
    compositorPtr->resize(widthToUse, heightToUse);
  }

  msFramebufferPtr->resize(widthToUse, heightToUse);

  if (accumTxPoolPtr) {
    accumTxPoolPtr->resize(widthToUse, heightToUse);
  }

  if (aaFramebufferPtr && (aaFramebufferPtr->getWidth() < widthToUse ||
                           aaFramebufferPtr->getHeight() < heightToUse)) {
    ctx_guard.activate(&aaFramebufferPtr->getDeviceContext());
    aaFramebufferPtr->resize(widthToUse, heightToUse);
  }

  if (smaaPassPtr &&
      (smaaPassPtr->getWidth() < widthToUse || smaaPassPtr->getHeight() < heightToUse)) {
    ctx_guard.activate(&smaaPassPtr->getDeviceContext());
    smaaPassPtr->resize(widthToUse, heightToUse);
  }

  if (distCompPtr &&
      (distCompPtr->getWidth() < widthToUse || distCompPtr->getHeight() < heightToUse)) {
    ctx_guard.activate(&distCompPtr->getDeviceContext());
    distCompPtr->resize(widthToUse, heightToUse);
  }
}

QueryIdMapPixelBufferUIntWkPtr RootPerGpuData::getInactiveRowIdMapPbo(uint32_t width,
                                                                      uint32_t height) {
  CHECK(pboPoolUIntPtr);
  return pboPoolUIntPtr->getInactiveRsrc(width, height);
}

void RootPerGpuData::setRowIdMapPboInactive(QueryIdMapPixelBufferUIntWkPtr& pbo) {
  CHECK(pboPoolUIntPtr);
  pboPoolUIntPtr->setRsrcInactive(pbo);
}

QueryIdMapPixelBufferIntWkPtr RootPerGpuData::getInactiveTableIdMapPbo(uint32_t width,
                                                                       uint32_t height) {
  CHECK(pboPoolIntPtr);
  return pboPoolIntPtr->getInactiveRsrc(width, height);
}

void RootPerGpuData::setTableIdMapPboInactive(QueryIdMapPixelBufferIntWkPtr& pbo) {
  CHECK(pboPoolIntPtr);
  pboPoolIntPtr->setRsrcInactive(pbo);
}

QueryAccumTxPool& RootPerGpuData::getAccumTxPool(QueryRenderCompositor* compositorPtr) {
  if (!accumTxPoolPtr) {
    CHECK(msFramebufferPtr);
    accumTxPoolPtr = std::make_unique<QueryAccumTxPool>(msFramebufferPtr->getWidth(),
                                                        msFramebufferPtr->getHeight(),
                                                        getDeviceContext(),
                                                        compositorPtr,
                                                        _shaderMgr);
  }

  return *accumTxPoolPtr;
}

TmpLineBufferWkPtrs* RootPerGpuData::getTmpLineBuffersForDataTable(
    const std::string& data_table_name) {
  auto itr = _tmpLineBufferWkPtrMap.find(data_table_name);
  if (itr != _tmpLineBufferWkPtrMap.end()) {
    return &(itr->second);
  }
  return nullptr;
}

TmpLineBufferWkPtrs& RootPerGpuData::createTmpLineBuffersForDataTable(
    const std::string& data_table_name) {
  auto itr = _tmpLineBufferWkPtrMap.find(data_table_name);
  RUNTIME_EX_ASSERT(itr == _tmpLineBufferWkPtrMap.end(),
                    "Line buffers for data table \"" + data_table_name +
                        "\" already allocated. Possible failed line render.");
  _tmpLineBufferWkPtrMap.insert(std::make_pair(data_table_name, TmpLineBufferWkPtrs()));
  return _tmpLineBufferWkPtrMap[data_table_name];
}

TmpPolyBufferWkPtrs* RootPerGpuData::getTmpPolyBuffersForDataTable(
    const std::string& data_table_name) {
  auto itr = _tmpPolyBufferWkPtrMap.find(data_table_name);
  if (itr != _tmpPolyBufferWkPtrMap.end()) {
    return &(itr->second);
  }
  return nullptr;
}

TmpPolyBufferWkPtrs& RootPerGpuData::createTmpPolyBuffersForDataTable(
    const std::string& data_table_name) {
  // Create the temporary wk pointers and get allocations
  auto itr = _tmpPolyBufferWkPtrMap.find(data_table_name);
  RUNTIME_EX_ASSERT(itr == _tmpPolyBufferWkPtrMap.end(),
                    "Poly buffers for data table \"" + data_table_name +
                        "\" already allocated. Possible failed poly render.");
  _tmpPolyBufferWkPtrMap.insert(std::make_pair(data_table_name, TmpPolyBufferWkPtrs()));
  return _tmpPolyBufferWkPtrMap[data_table_name];
}

void RootPerGpuData::createRowsAndPolysPerRenderGroupForDataTable(
    const std::string& data_table_name,

    RowsAndPolysPerRenderGroupUqPtr&& rowsAndPolysPerRenderGroup) {
  // capture the rowsAndPolysPerRenderGroup data for this data table
  auto itr = _tmpRowsAndPolysPerRenderGroupMap.find(data_table_name);
  RUNTIME_EX_ASSERT(itr == _tmpRowsAndPolysPerRenderGroupMap.end(),
                    "RowsAndPolysPerRenderGroup for data table \"" + data_table_name +
                        "\" already allocated. Possible failed poly render.");
  // store in the temp table; this takes a copy but it will be std::move'd from here into
  // the BQPDT PerGpuData later
  _tmpRowsAndPolysPerRenderGroupMap.emplace(
      std::make_pair(data_table_name, std::move(rowsAndPolysPerRenderGroup)));
}

bool RootPerGpuData::hasRowsAndPolysPerRenderGroupForDataTable(
    const std::string& data_table_name) {
  return _tmpRowsAndPolysPerRenderGroupMap.find(data_table_name) !=
         _tmpRowsAndPolysPerRenderGroupMap.end();
}

RowsAndPolysPerRenderGroupUqPtr
RootPerGpuData::extractRowsAndPolysPerRenderGroupForDataTable(
    const std::string& data_table_name) {
  auto itr = _tmpRowsAndPolysPerRenderGroupMap.find(data_table_name);
  RUNTIME_EX_ASSERT(itr != _tmpRowsAndPolysPerRenderGroupMap.end(),
                    "RowsAndPolysPerRenderGroup for data table \"" + data_table_name +
                        "\" does not exist.");
  auto tmp = std::move(itr->second);
  _tmpRowsAndPolysPerRenderGroupMap.erase(itr);
  return tmp;
}

void RootPerGpuData::releaseLineAndPolyBuffers() {
  // for each temp map, inactivate the buffer resources
  // note that line indices are optional
  for (auto& entry : _tmpLineBufferWkPtrMap) {
    vboBufferPoolPtr->setRsrcInactive(entry.second.verts);
    iboBufferPoolPtr->setRsrcInactive(entry.second.indices);
    ssboBufferPoolPtr->setRsrcInactive(entry.second.perRowData);
    indvboBufferPoolPtr->setRsrcInactive(entry.second.indirectVertexStruct);
    indiboBufferPoolPtr->setRsrcInactive(entry.second.indirectIndexStruct);
  }
  for (auto& entry : _tmpPolyBufferWkPtrMap) {
    vboBufferPoolPtr->setRsrcInactive(entry.second.verts);
    indvboBufferPoolPtr->setRsrcInactive(entry.second.lineDrawStruct);
    indvboBufferPoolPtr->setRsrcInactive(entry.second.polyDrawStruct);
    indvboBufferPoolPtr->setRsrcInactive(entry.second.boundsDrawStruct);
    ssboBufferPoolPtr->setRsrcInactive(entry.second.perRowData);
  }

  // empty the temp maps
  _tmpLineBufferWkPtrMap.clear();
  _tmpPolyBufferWkPtrMap.clear();
  _tmpRowsAndPolysPerRenderGroupMap.clear();
}

void RootPerGpuData::_clearResources() {
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);

  smaaPassPtr.reset();
  _tmpLineBufferWkPtrMap.clear();
  _tmpPolyBufferWkPtrMap.clear();
  indiboBufferPoolPtr.reset();
  indvboBufferPoolPtr.reset();
  ssboBufferPoolPtr.reset();
  iboBufferPoolPtr.reset();
  iboBufferPoolPtr.reset();
  vboBufferPoolPtr.reset();
  accumTxPoolPtr.reset();
  pboPoolIntPtr.reset();
  pboPoolUIntPtr.reset();
  pboPoolUIntPtr.reset();
  aaFramebufferPtr.reset();
  msFramebufferPtr.reset();
  queryResultBufferPtr.reset();
}

GpuId BasePerGpuData::getGpuId() const {
  return rootPerGpuData.getGpuId();
}

const ::GfxDriver::DeviceContext& BasePerGpuData::getDeviceContext() const {
  return rootPerGpuData.getDeviceContext();
}

::GfxDriver::GL::GLResourceManager& BasePerGpuData::getResourceManager() const {
  return rootPerGpuData.getResourceManager();
}

void BasePerGpuData::resize(const uint32_t width,
                            const uint32_t height,
                            QueryRenderCompositor* compositorPtr,
                            DistributedRenderBufferCompositor* distCompPtr) {
  rootPerGpuData.resize(width, height, compositorPtr, distCompPtr);
}

QueryFramebuffer* BasePerGpuData::getRenderFramebuffer() const {
  return rootPerGpuData.getRenderFramebuffer();
}

QueryFramebuffer* BasePerGpuData::getAntiAliasingFramebuffer() const {
  return rootPerGpuData.getAntiAliasingFramebuffer();
}

QueryIdMapPixelBufferUIntWkPtr BasePerGpuData::getInactiveRowIdMapPbo(uint32_t width,
                                                                      uint32_t height) {
  return rootPerGpuData.getInactiveRowIdMapPbo(width, height);
}

void BasePerGpuData::setRowIdMapPboInactive(QueryIdMapPixelBufferUIntWkPtr& pbo) {
  rootPerGpuData.setRowIdMapPboInactive(pbo);
}

QueryIdMapPixelBufferIntWkPtr BasePerGpuData::getInactiveTableIdMapPbo(uint32_t width,
                                                                       uint32_t height) {
  return rootPerGpuData.getInactiveTableIdMapPbo(width, height);
}

void BasePerGpuData::setTableIdMapPboInactive(QueryIdMapPixelBufferIntWkPtr& pbo) {
  rootPerGpuData.setTableIdMapPboInactive(pbo);
}

bool BasePerGpuData::hasAccumTxPool() const {
  return rootPerGpuData.hasAccumTxPool();
}

QueryAccumTxPool& BasePerGpuData::getAccumTxPool(QueryRenderCompositor* compositorPtr) {
  return rootPerGpuData.getAccumTxPool(compositorPtr);
}

}  // namespace QueryRenderer
