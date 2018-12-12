#include "QueryRenderCompositor.h"
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/RenderError.h>
#include "egl/EglQueryRenderCompositorImpl.h"
namespace QueryRenderer {

using ::GfxDriver::DeviceContext;
using ::GfxDriver::GL::GLTexture2d;
using ::GfxDriver::GL::GLTexture2dShPtr;
using ::GfxDriver::GL::OpenGLContext;

QueryRenderCompositor::QueryRenderCompositor(QueryRenderManager* prnt,
                                             const DeviceContext& deviceContext,
                                             const size_t width,
                                             const size_t height,
                                             const size_t numSamples,
                                             const bool doHitTest,
                                             const bool doDepthTest,
                                             const bool doStencil,
                                             const bool supportsInt64) {
  _implPtr = std::make_unique<Impl::EGL::EglQueryRenderCompositorImpl>(prnt,
                                                                       deviceContext,
                                                                       width,
                                                                       height,
                                                                       numSamples,
                                                                       doHitTest,
                                                                       doDepthTest,
                                                                       doStencil,
                                                                       supportsInt64);
}

QueryRenderCompositor::~QueryRenderCompositor() {}

size_t QueryRenderCompositor::getWidth() const {
  CHECK(_implPtr);
  return _implPtr->getWidth();
}

size_t QueryRenderCompositor::getHeight() const {
  CHECK(_implPtr);
  return _implPtr->getHeight();
}

size_t QueryRenderCompositor::getNumSamples() const {
  CHECK(_implPtr);
  return _implPtr->getNumSamples();
}

bool QueryRenderCompositor::doHitTest() const {
  CHECK(_implPtr);
  return _implPtr->doHitTest();
}

bool QueryRenderCompositor::doDepthTest() const {
  CHECK(_implPtr);
  return _implPtr->doDepthTest();
}

bool QueryRenderCompositor::doStencil() const {
  CHECK(_implPtr);
  return _implPtr->doStencil();
}

const DeviceContext& QueryRenderCompositor::getDeviceContext() const {
  CHECK(_implPtr);
  return _implPtr->getDeviceContext();
}

QueryFramebufferShPtr QueryRenderCompositor::getFramebuffer() const {
  CHECK(_implPtr);
  return _implPtr->getFramebuffer();
}

void QueryRenderCompositor::resize(size_t width, size_t height) {
  CHECK(_implPtr);
  _implPtr->resize(width, height);
}

QueryFramebufferShPtr QueryRenderCompositor::render(
    QueryRenderer* queryRenderer,
    const std::set<GpuId>& usedGpus,
    PerPassGpuCBFunc perPassGpuOverrideCB,
    PassCompleteCBFunc passCompleteOverrideCB) {
  CHECK(_implPtr);
  _implPtr->render(queryRenderer, usedGpus, perPassGpuOverrideCB, passCompleteOverrideCB);
  return _implPtr->getFramebuffer();
}

std::shared_ptr<unsigned char> QueryRenderCompositor::readColorBuffer(size_t startx,
                                                                      size_t starty,
                                                                      int width,
                                                                      int height) {
  CHECK(_implPtr);
  return _implPtr->readColorBuffer(startx, starty, width, height);
}

std::shared_ptr<unsigned int> QueryRenderCompositor::readRowIdBuffer(
    const bool leastSignificantBits,
    size_t startx,
    size_t starty,
    int width,
    int height) {
  CHECK(_implPtr);
  return _implPtr->readRowIdBuffer(leastSignificantBits, startx, starty, width, height);
}

std::shared_ptr<int> QueryRenderCompositor::readTableIdBuffer(size_t startx,
                                                              size_t starty,
                                                              int width,
                                                              int height) {
  CHECK(_implPtr);
  return _implPtr->readTableIdBuffer(startx, starty, width, height);
}

void QueryRenderCompositor::copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                                                 const bool leastSignificantBits) {
  CHECK(_implPtr);
  return _implPtr->copyRowIdBufferToPbo(pbo, leastSignificantBits);
}

void QueryRenderCompositor::copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo) {
  CHECK(_implPtr);
  return _implPtr->copyTableIdBufferToPbo(pbo);
}

::GfxDriver::GL::GLTexture2dShPtr QueryRenderCompositor::createFboTexture2d(
    const ::GfxDriver::DeviceContext& deviceCtx,
    FboAttachment texType) {
  GLTexture2dShPtr rtn = _implPtr->createFboTexture2d(deviceCtx, texType);
  return rtn;
}

void QueryRenderCompositor::registerAccumulatorTexture(
    ::GfxDriver::GL::GLTexture2dShPtr& tex,
    size_t accumIdx,
    size_t numTexturesInArray) {
  CHECK(_implPtr);
  return _implPtr->registerAccumulatorTexture(tex, accumIdx, numTexturesInArray);
}

void QueryRenderCompositor::unregisterAccumulatorTexture(
    const ::GfxDriver::GL::GLTexture2dShPtr& tex,
    size_t accumIdx) {
  CHECK(_implPtr);
  return _implPtr->unregisterAccumulatorTexture(tex, accumIdx);
}

void QueryRenderCompositor::unregisterAllAccumulatorTextures() {
  CHECK(_implPtr);
  return _implPtr->unregisterAllAccumulatorTextures();
}

::GfxDriver::GL::GLTexture2dArrayShPtr
QueryRenderCompositor::getAccumulationTextureArrayPtr() {
  CHECK(_implPtr);
  return _implPtr->getAccumulationTextureArrayPtr();
}

}  // namespace QueryRenderer
