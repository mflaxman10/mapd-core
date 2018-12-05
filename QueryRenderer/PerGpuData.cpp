#include "PerGpuData.h"
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include "Rendering/DistributedRenderBufferCompositor.h"
#include "Rendering/QueryAccumTxPool.h"
#include "Rendering/QueryFramebuffer.h"
#include "Rendering/QueryIdMapPboPool.h"
#include "Rendering/QueryRenderCompositor.h"
#include "Rendering/QueryRenderSMAAPass.h"

namespace QueryRenderer {

RootPerGpuData::RootPerGpuData(GpuId gpuId) : gpuId(gpuId) {}

RootPerGpuData::~RootPerGpuData() {
  // need to make active to properly destroy gpu resources
  // TODO(croot): reset to previously active renderer?

  // TODO(scb): explictly null shared pointers so we can
  // bind and lock the context during shutdown
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(deviceContextPtr.get(), false);
}

::GfxDriver::DeviceContextShPtr RootPerGpuData::getDeviceContextShPtr() {
  return deviceContextPtr;
}

::GfxDriver::GL::GLResourceManagerShPtr RootPerGpuData::getResourceManagerShPtr() {
  CHECK(deviceContextPtr);
  return dynamic_cast<::GfxDriver::GL::OpenGLContext*>(deviceContextPtr.get())
      ->getResourceManager();
}

::GfxDriver::GL::OpenGLContext* RootPerGpuData::_getGLContext_deprecate() {
  if (deviceContextPtr) {
    ::GfxDriver::DeviceContext* deviceContext = deviceContextPtr.get();
    return dynamic_cast<::GfxDriver::GL::OpenGLContext*>(deviceContext);
  }
  return nullptr;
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
    auto deviceContext = compositorPtr->getDeviceContext();
    CHECK(deviceContext);
    ctx_guard.activate(deviceContext);
    compositorPtr->resize(widthToUse, heightToUse);
  }

  msFramebufferPtr->resize(widthToUse, heightToUse);

  if (accumTxPoolPtr) {
    accumTxPoolPtr->resize(widthToUse, heightToUse);
  }

  if (aaFramebufferPtr && (aaFramebufferPtr->getWidth() < widthToUse ||
                           aaFramebufferPtr->getHeight() < heightToUse)) {
    ctx_guard.activate(aaFramebufferPtr->getDeviceContext());
    aaFramebufferPtr->resize(widthToUse, heightToUse);
  }

  if (smaaPassPtr &&
      (smaaPassPtr->getWidth() < widthToUse || smaaPassPtr->getHeight() < heightToUse)) {
    ctx_guard.activate(smaaPassPtr->getDeviceContextShPtr().get());
    smaaPassPtr->resize(widthToUse, heightToUse);
  }

  if (distCompPtr &&
      (distCompPtr->getWidth() < widthToUse || distCompPtr->getHeight() < heightToUse)) {
    ctx_guard.activate(distCompPtr->getDeviceContext());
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

QueryAccumTxPoolShPtr RootPerGpuData::getAccumTxPool(
    QueryRenderCompositorShPtr compositorPtr) {
  if (!accumTxPoolPtr) {
    auto glContextPtr =
        std::dynamic_pointer_cast<::GfxDriver::GL::OpenGLContext>(deviceContextPtr);
    CHECK(glContextPtr);
    CHECK(msFramebufferPtr);
    accumTxPoolPtr.reset(new QueryAccumTxPool(msFramebufferPtr->getWidth(),
                                              msFramebufferPtr->getHeight(),
                                              glContextPtr,
                                              compositorPtr));
  }

  return accumTxPoolPtr;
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
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(deviceContextPtr.get(), false);

  CHECK_LE(smaaPassPtr.use_count(), 1);
  smaaPassPtr.reset();
  _tmpLineBufferWkPtrMap.clear();
  _tmpPolyBufferWkPtrMap.clear();
  CHECK_LE(indiboBufferPoolPtr.use_count(), 1);
  indiboBufferPoolPtr.reset();
  CHECK_LE(indvboBufferPoolPtr.use_count(), 1);
  indvboBufferPoolPtr.reset();
  CHECK_LE(ssboBufferPoolPtr.use_count(), 1);
  ssboBufferPoolPtr.reset();
  CHECK_LE(iboBufferPoolPtr.use_count(), 1);
  iboBufferPoolPtr.reset();
  CHECK_LE(iboBufferPoolPtr.use_count(), 1);
  iboBufferPoolPtr.reset();
  CHECK_LE(vboBufferPoolPtr.use_count(), 1);
  vboBufferPoolPtr.reset();
  CHECK_LE(accumTxPoolPtr.use_count(), 1);
  accumTxPoolPtr.reset();
  CHECK_LE(pboPoolIntPtr.use_count(), 1);
  pboPoolIntPtr.reset();
  CHECK_LE(pboPoolUIntPtr.use_count(), 1);
  pboPoolUIntPtr.reset();
  CHECK_LE(pboPoolUIntPtr.use_count(), 1);
  pboPoolUIntPtr.reset();
  CHECK_LE(aaFramebufferPtr.use_count(), 1);
  aaFramebufferPtr.reset();
  CHECK_LE(msFramebufferPtr.use_count(), 1);
  msFramebufferPtr.reset();
  CHECK_LE(queryResultBufferPtr.use_count(), 1);
  queryResultBufferPtr.reset();
}

GpuId BasePerGpuData::getGpuId() const {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();

  RUNTIME_EX_ASSERT(qrmGpuDataShPtr,
                    "Cannot get gpu id. Root gpu info has been deleted.");
  return qrmGpuDataShPtr->gpuId;
}

::GfxDriver::DeviceContextShPtr BasePerGpuData::getDeviceContextShPtr() {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    return qrmGpuDataShPtr->getDeviceContextShPtr();
  }

  return nullptr;
}

::GfxDriver::GL::GLResourceManagerShPtr BasePerGpuData::getResourceManagerShPtr() {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    auto glContext = dynamic_cast<::GfxDriver::GL::OpenGLContext*>(
        qrmGpuDataShPtr->getDeviceContextShPtr().get());
    CHECK(glContext);
    return glContext->getResourceManager();
  }

  return nullptr;
}

void BasePerGpuData::resize(const uint32_t width,
                            const uint32_t height,
                            QueryRenderCompositorShPtr& compositorPtr,
                            DistributedRenderBufferCompositorShPtr& distCompPtr) {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    qrmGpuDataShPtr->resize(width, height, compositorPtr.get(), distCompPtr.get());
  }
}

QueryFramebufferShPtr BasePerGpuData::getRenderFramebuffer() {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  CHECK(qrmGpuDataShPtr);
  return qrmGpuDataShPtr->getRenderFramebuffer();
}

QueryFramebufferShPtr BasePerGpuData::getAntiAliasingFramebuffer() {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  CHECK(qrmGpuDataShPtr);
  return qrmGpuDataShPtr->getAntiAliasingFramebuffer();
}

QueryIdMapPixelBufferUIntWkPtr BasePerGpuData::getInactiveRowIdMapPbo(uint32_t width,
                                                                      uint32_t height) {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  CHECK(qrmGpuDataShPtr);
  return qrmGpuDataShPtr->getInactiveRowIdMapPbo(width, height);
}

void BasePerGpuData::setRowIdMapPboInactive(QueryIdMapPixelBufferUIntWkPtr& pbo) {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    qrmGpuDataShPtr->setRowIdMapPboInactive(pbo);
  }
}

QueryIdMapPixelBufferIntWkPtr BasePerGpuData::getInactiveTableIdMapPbo(uint32_t width,
                                                                       uint32_t height) {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  CHECK(qrmGpuDataShPtr);
  return qrmGpuDataShPtr->getInactiveTableIdMapPbo(width, height);
}

void BasePerGpuData::setTableIdMapPboInactive(QueryIdMapPixelBufferIntWkPtr& pbo) {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    qrmGpuDataShPtr->setTableIdMapPboInactive(pbo);
  }
}

bool BasePerGpuData::hasAccumTxPool() const {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  return (qrmGpuDataShPtr != nullptr && qrmGpuDataShPtr->hasAccumTxPool());
}

QueryAccumTxPoolShPtr BasePerGpuData::getAccumTxPool(
    QueryRenderCompositorShPtr& compositorPtr) {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  CHECK(qrmGpuDataShPtr);
  return qrmGpuDataShPtr->getAccumTxPool(compositorPtr);
}

}  // namespace QueryRenderer
