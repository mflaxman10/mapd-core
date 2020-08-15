#include "PerGpuData.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/RenderLogger.h"
#include "Rendering/DistributedRenderBufferCompositor.h"
#include "Rendering/QueryAccumTxPool.h"
#include "Rendering/QueryFramebuffer.h"
#include "Rendering/QueryIdMapPboPool.h"
#include "Rendering/QueryRenderCompositor.h"
#include "Rendering/QueryRenderSMAAPass.h"

namespace QueryRenderer {

void AccumExtentsPipelines::destroyPipelines(gfx::ResourceManager& resource_mgr) {
  for (int i = 0; i < kCount; ++i) {
    if (extentsPipelines[i]) {
      resource_mgr.destroyPipeline(std::move(extentsPipelines[i]));
    }
    if (stdDevPipelines[i]) {
      resource_mgr.destroyPipeline(std::move(stdDevPipelines[i]));
    }
  }
}

RootPerGpuData::RootPerGpuData(gfx::DeviceContextUqPtr&& deviceContext)
    : deviceContextPtr(std::move(deviceContext)) {}

RootPerGpuData::~RootPerGpuData() {
  // need to make active to properly destroy gpu resources
  // TODO(croot): reset to previously active renderer?

  // TODO(scb): explictly null shared pointers so we can
  // bind and lock the context during shutdown
  gfx::DeviceContext::ContextGuard ctx_guard(deviceContextPtr.get(), false);
}

GpuId RootPerGpuData::getGpuId() const {
  return getDeviceContext().getGpuId();
}

const gfx::DeviceContext& RootPerGpuData::getDeviceContext() const {
  CHECK(deviceContextPtr);
  return *deviceContextPtr;
}

gfx::ResourceManager& RootPerGpuData::getResourceManager() const {
  return deviceContextPtr->getResourceManager();
}

gfx::CommandList& RootPerGpuData::getCommandList() const {
  return deviceContextPtr->getCommandList();
}

void RootPerGpuData::prepareRenderTargets(uint32_t width, uint32_t height) {
  RENDER_LOG_SCOPE_P(getGpuId());
  gfx::DeviceContext::ContextGuard ctx_guard(deviceContextPtr.get(), true);
  CHECK(msFramebufferPtr);
  msFramebufferPtr->resize(width, height);

  if (accumTxPoolPtr) {
    accumTxPoolPtr->resizeTextures(width, height);
  }

  if (aaFramebufferPtr) {
    aaFramebufferPtr->resize(width, height);
  }
}

gfx::RenderPass& RootPerGpuData::getCommonRenderPass(CommonRenderPassType type) const {
  CHECK(type != CommonRenderPassType::kCount);
  auto* render_pass = commonRenderPasses[static_cast<int>(type)].get();
  CHECK(render_pass);
  return *render_pass;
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

QueryAccumTxPool& RootPerGpuData::getAccumTxPool() {
  if (!accumTxPoolPtr) {
    CHECK(msFramebufferPtr);
    accumTxPoolPtr = std::make_unique<QueryAccumTxPool>(
        msFramebufferPtr->getWidth(), msFramebufferPtr->getHeight(), getDeviceContext());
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
    ssboBufferPoolPtr->setRsrcInactive(entry.second.per_row_data);
    indvboBufferPoolPtr->setRsrcInactive(entry.second.indirectVertexStruct);
    indiboBufferPoolPtr->setRsrcInactive(entry.second.indirectIndexStruct);
  }
  for (auto& entry : _tmpPolyBufferWkPtrMap) {
    vboBufferPoolPtr->setRsrcInactive(entry.second.verts);
    indvboBufferPoolPtr->setRsrcInactive(entry.second.line_draw_struct);
    indvboBufferPoolPtr->setRsrcInactive(entry.second.poly_draw_struct);
    indvboBufferPoolPtr->setRsrcInactive(entry.second.bounds_draw_struct);
    ssboBufferPoolPtr->setRsrcInactive(entry.second.per_row_data);
  }

  // empty the temp maps
  _tmpLineBufferWkPtrMap.clear();
  _tmpPolyBufferWkPtrMap.clear();
  _tmpRowsAndPolysPerRenderGroupMap.clear();
}

void RootPerGpuData::_clearResources() {
  gfx::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);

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

  auto& resource_mgr = getResourceManager();
  if (accumExtentsPipelinesPtr) {
    accumExtentsPipelinesPtr->destroyPipelines(resource_mgr);
    accumExtentsPipelinesPtr = nullptr;
  }

  for (auto& render_pass : commonRenderPasses) {
    resource_mgr.destroyRenderPass(std::move(render_pass));
  }
}

GpuId BasePerGpuData::getGpuId() const {
  return rootPerGpuData.getGpuId();
}

const gfx::DeviceContext& BasePerGpuData::getDeviceContext() const {
  return rootPerGpuData.getDeviceContext();
}

gfx::ResourceManager& BasePerGpuData::getResourceManager() const {
  return rootPerGpuData.getResourceManager();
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

QueryAccumTxPool& BasePerGpuData::getAccumTxPool() {
  return rootPerGpuData.getAccumTxPool();
}

}  // namespace QueryRenderer
