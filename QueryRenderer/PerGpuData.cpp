#include "PerGpuData.h"
#include <Rendering/Renderer/GL/GLRenderer.h>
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
  makeActiveOnCurrentThread();
}

void RootPerGpuData::makeActiveOnCurrentThread() const {
  CHECK(rendererPtr);
  rendererPtr->makeActiveOnCurrentThread();
}

void RootPerGpuData::makeInactive() const {
  CHECK(rendererPtr);
  rendererPtr->makeInactive();
}

::Rendering::Renderer* RootPerGpuData::getRenderer() {
  if (rendererPtr) {
    return rendererPtr.get();
  }
  return nullptr;
}

::Rendering::GL::GLRenderer* RootPerGpuData::getGLRenderer() {
  if (rendererPtr) {
    ::Rendering::Renderer* renderer = rendererPtr.get();
    return dynamic_cast<::Rendering::GL::GLRenderer*>(renderer);
  }

  return nullptr;
}

::Rendering::GL::GLRendererShPtr RootPerGpuData::getGLRendererShPtr() {
  return std::dynamic_pointer_cast<::Rendering::GL::GLRenderer>(rendererPtr);
}

void RootPerGpuData::resize(const size_t width,
                            const size_t height,
                            QueryRenderCompositorShPtr& compositorPtr,
                            DistributedRenderBufferCompositorShPtr& distCompPtr) {
  CHECK(msFramebufferPtr);

  ::Rendering::GL::GLRenderer* prevRenderer =
      ::Rendering::GL::GLRenderer::getCurrentThreadRenderer();
  bool reset = false;

  auto setRenderer = [prevRenderer, &reset](::Rendering::GL::GLRenderer* renderer) {
    CHECK(renderer);
    if (!reset && renderer != prevRenderer) {
      reset = true;
      renderer->makeActiveOnCurrentThread();
    }
  };

  const auto widthToUse = std::max(width, msFramebufferPtr->getWidth());
  const auto heightToUse = std::max(height, msFramebufferPtr->getHeight());

  // need to resize the compositor first
  if (compositorPtr && (compositorPtr->getWidth() < widthToUse ||
                        compositorPtr->getHeight() < heightToUse)) {
    setRenderer(compositorPtr->getGLRenderer());
    compositorPtr->resize(widthToUse, heightToUse);
  }

  msFramebufferPtr->resize(widthToUse, heightToUse);

  if (accumTxPoolPtr) {
    accumTxPoolPtr->resize(widthToUse, heightToUse);
  }

  if (aaFramebufferPtr && (aaFramebufferPtr->getWidth() < widthToUse ||
                           aaFramebufferPtr->getHeight() < heightToUse)) {
    setRenderer(aaFramebufferPtr->getGLRenderer());
    aaFramebufferPtr->resize(widthToUse, heightToUse);
  }

  if (smaaPassPtr &&
      (smaaPassPtr->getWidth() < widthToUse || smaaPassPtr->getHeight() < heightToUse)) {
    setRenderer(smaaPassPtr->getGLRenderer());
    smaaPassPtr->resize(widthToUse, heightToUse);
  }

  if (distCompPtr &&
      (distCompPtr->getWidth() < widthToUse || distCompPtr->getHeight() < heightToUse)) {
    setRenderer(distCompPtr->getGLRenderer());
    distCompPtr->resize(widthToUse, heightToUse);
  }

  if (reset) {
    prevRenderer->makeActiveOnCurrentThread();
  }
}

QueryIdMapPixelBufferUIntWkPtr RootPerGpuData::getInactiveRowIdMapPbo(size_t width,
                                                                      size_t height) {
  CHECK(pboPoolUIntPtr);
  return pboPoolUIntPtr->getInactiveRsrc(width, height);
}

void RootPerGpuData::setRowIdMapPboInactive(QueryIdMapPixelBufferUIntWkPtr& pbo) {
  CHECK(pboPoolUIntPtr);
  pboPoolUIntPtr->setRsrcInactive(pbo);
}

QueryIdMapPixelBufferIntWkPtr RootPerGpuData::getInactiveTableIdMapPbo(size_t width,
                                                                       size_t height) {
  CHECK(pboPoolIntPtr);
  return pboPoolIntPtr->getInactiveRsrc(width, height);
}

void RootPerGpuData::setTableIdMapPboInactive(QueryIdMapPixelBufferIntWkPtr& pbo) {
  CHECK(pboPoolIntPtr);
  pboPoolIntPtr->setRsrcInactive(pbo);
}

QueryAccumTxPoolShPtr RootPerGpuData::getAccumTxPool(
    QueryRenderCompositorShPtr& compositorPtr) {
  if (!accumTxPoolPtr) {
    auto glRenderer = std::dynamic_pointer_cast<::Rendering::GL::GLRenderer>(rendererPtr);
    CHECK(glRenderer);
    accumTxPoolPtr.reset(new QueryAccumTxPool(glRenderer, compositorPtr));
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
  makeActiveOnCurrentThread();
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

void BasePerGpuData::makeActiveOnCurrentThread() const {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    qrmGpuDataShPtr->makeActiveOnCurrentThread();
  }
}

void BasePerGpuData::makeInactive() const {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    qrmGpuDataShPtr->makeInactive();
  }
}

::Rendering::Renderer* BasePerGpuData::getRenderer() {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    return qrmGpuDataShPtr->getRenderer();
  }

  return nullptr;
}

::Rendering::GL::GLRenderer* BasePerGpuData::getGLRenderer() {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    return qrmGpuDataShPtr->getGLRenderer();
  }

  return nullptr;
}

::Rendering::GL::GLRendererShPtr BasePerGpuData::getGLRendererShPtr() {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    return qrmGpuDataShPtr->getGLRendererShPtr();
  }

  return nullptr;
}

void BasePerGpuData::resize(const size_t width,
                            const size_t height,
                            QueryRenderCompositorShPtr& compositorPtr,
                            DistributedRenderBufferCompositorShPtr& distCompPtr) {
  RootPerGpuDataShPtr qrmGpuDataShPtr = rootPerGpuData.lock();
  if (qrmGpuDataShPtr) {
    qrmGpuDataShPtr->resize(width, height, compositorPtr, distCompPtr);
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

QueryIdMapPixelBufferUIntWkPtr BasePerGpuData::getInactiveRowIdMapPbo(size_t width,
                                                                      size_t height) {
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

QueryIdMapPixelBufferIntWkPtr BasePerGpuData::getInactiveTableIdMapPbo(size_t width,
                                                                       size_t height) {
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
