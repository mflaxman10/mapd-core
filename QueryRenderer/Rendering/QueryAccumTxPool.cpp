#include "QueryAccumTxPool.h"
#include "QueryRenderCompositor.h"
#include "shaders/accumulatorTx_findExtents_frag.h"
#include "shaders/accumulatorTx_findStdDev_frag.h"

#include <Rendering/Objects/Array2d.h>
#include <Rendering/RenderError.h>
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <Rendering/ShaderCompiler/Library.h>

#include <limits>

using namespace gl;

namespace QueryRenderer {

using ::Rendering::GL::GLRenderer;
using ::Rendering::GL::GLRendererShPtr;
using ::Rendering::GL::GLRendererWkPtr;
using ::Rendering::GL::Resources::GLTexture2dShPtr;

bool QueryAccumTxPool::containerCmp(const AccumTxContainer* a,
                                    const AccumTxContainer* b) {
  return a->accumTxIdx < b->accumTxIdx;
}

const size_t QueryAccumTxPool::maxTextures = 500;

QueryAccumTxPool::QueryAccumTxPool(GLRendererShPtr& renderer,
                                   QueryRenderCompositorShPtr compositorPtr)
    : _rendererPtr(renderer)
    , _compositorPtr(compositorPtr)
    , _inactiveAccumTxQueue(&QueryAccumTxPool::containerCmp) {
  CHECK(renderer);
}

QueryAccumTxPool::~QueryAccumTxPool() {
  if (_accumTxMap.size() || clearPboPtr) {
    if (_compositorPtr) {
      _compositorPtr->unregisterAllAccumulatorTextures();
    }
    GLRendererShPtr renderer = _rendererPtr.lock();
    if (renderer) {
      // make the renderer active to delete all the resources
      // TODO(scb): get control of resource teardown. The owner of the shared resource
      // objects and pools needs to explictly trigger their destruction.
      ::Rendering::Renderer::ContextGuard ctx_guard(renderer.get(), false);
    }
  }
}

void QueryAccumTxPool::_createTx(::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                                 size_t width,
                                 size_t height,
                                 size_t idx,
                                 size_t numTextures) {
  RUNTIME_EX_ASSERT(_accumTxMap.size() < maxTextures,
                    "Max number of accumulation textures in pool reached!");
  auto samplingParams = ::Rendering::GL::Resources::GLTexture2dSampleProps(
      GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
  auto txPtr = rsrcMgr->createTexture2d(
      width, height, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, 1, samplingParams);
  auto txItr = _accumTxMap.emplace(new AccumTxContainer(txPtr, idx)).first;
  _inactiveAccumTxQueue.insert(dynamic_cast<const AccumTxContainer*>(txItr->get()));

  if (_compositorPtr) {
    _compositorPtr->registerAccumulatorTexture(txPtr, idx, numTextures);
  }
}

void QueryAccumTxPool::_initialize(size_t width, size_t height, size_t numTextures) {
  // NOTE: call of this function must lock the _poolMtx

  GLRendererShPtr renderer = _rendererPtr.lock();
  CHECK(renderer);
  auto rsrcMgr = renderer->getResourceManager();

  if (numTextures > 0) {
    if (!clearPboPtr) {
      ::Rendering::Objects::Array2d<unsigned int> clearData(width, height, 0);
      clearPboPtr = rsrcMgr->createPixelBuffer2d(
          width, height, GL_RED_INTEGER, GL_UNSIGNED_INT, clearData.getDataPtr());
    }
  }

  auto itr = _inactiveAccumTxQueue.begin();
  for (size_t i = 0; i < numTextures; ++i) {
    while (itr != _inactiveAccumTxQueue.end() && (*itr)->accumTxIdx < i) {
      itr++;
    }

    if (itr == _inactiveAccumTxQueue.end()) {
      for (size_t j = i; j < numTextures; ++j) {
        _createTx(rsrcMgr, width, height, j, numTextures);
      }
      break;
    } else if ((*itr)->accumTxIdx > i) {
      _createTx(rsrcMgr, width, height, i, numTextures);
    } else {
      itr++;
    }
  }
}

void QueryAccumTxPool::_cleanupUnusedTxs() {
  // NOTE: caller of this functino must lock _poolMtx

  // delete accumTxs that have been inactive for a while
  static const std::chrono::milliseconds maxAccumTxIdleTime =
      std::chrono::milliseconds(300000);  // 5 minutes
  std::chrono::milliseconds cutoffTime = getCurrentTimeMS() - maxAccumTxIdleTime;

  auto itr = _inactiveAccumTxQueue.begin();
  decltype(itr) nextitr;
  while (itr != _inactiveAccumTxQueue.end()) {
    if ((*itr)->lastUsedTime < cutoffTime) {
      auto accumItr = _accumTxMap.find((*itr)->tx);
      if (_compositorPtr) {
        _compositorPtr->unregisterAccumulatorTexture((*itr)->tx, (*itr)->accumTxIdx);
      }
      CHECK(accumItr != _accumTxMap.end());
      _accumTxMap.erase(accumItr);

      nextitr = itr;
      nextitr++;
      _inactiveAccumTxQueue.erase(itr);
      itr = nextitr;
    } else {
      itr++;
    }
  }
}

GLTexture2dShPtr QueryAccumTxPool::getInactiveAccumTx(size_t width, size_t height) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  GLTexture2dShPtr rtn;

  _initialize(width, height, 1);

  auto itr = _inactiveAccumTxQueue.begin();
  CHECK(itr != _inactiveAccumTxQueue.end() && (*itr)->accumTxIdx == 0);

  rtn = (*itr)->tx;
  _inactiveAccumTxQueue.erase(itr);

  auto widthToUse = std::max(width, rtn->getWidth());
  auto heightToUse = std::max(height, rtn->getHeight());

  if (widthToUse > clearPboPtr->getWidth() || heightToUse > clearPboPtr->getHeight()) {
    ::Rendering::Objects::Array2d<unsigned int> clearData(widthToUse, heightToUse, 0);
    clearPboPtr->resize(widthToUse, heightToUse, clearData.getDataPtr());
    rtn->resize(widthToUse, heightToUse);
  }

  // TODO(croot): clear the texture with the clear pbo before returning
  rtn->copyPixelsFromPixelBuffer(clearPboPtr, 0, 0, width, height);

  return rtn;
}

std::vector<GLTexture2dShPtr> QueryAccumTxPool::getInactiveAccumTx(size_t width,
                                                                   size_t height,
                                                                   size_t numTextures) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  std::vector<GLTexture2dShPtr> rtn(numTextures);

  _initialize(width, height, numTextures);

  CHECK(clearPboPtr);

  auto widthToUse = std::max(width, clearPboPtr->getWidth());
  auto heightToUse = std::max(height, clearPboPtr->getHeight());

  if (widthToUse > clearPboPtr->getWidth() || heightToUse > clearPboPtr->getHeight()) {
    ::Rendering::Objects::Array2d<unsigned int> clearData(widthToUse, heightToUse, 0);
    clearPboPtr->resize(widthToUse, heightToUse, clearData.getDataPtr());
  }

  GLTexture2dShPtr txPtr;
  decltype(_inactiveAccumTxQueue)::iterator itr, nextitr;
  itr = _inactiveAccumTxQueue.begin();

  for (size_t i = 0; i < numTextures; ++i) {
    while (itr != _inactiveAccumTxQueue.end() && (*itr)->accumTxIdx < i) {
      itr++;
    }
    CHECK(itr != _inactiveAccumTxQueue.end() && (*itr)->accumTxIdx == i);

    txPtr = (*itr)->tx;

    nextitr = itr;
    nextitr++;
    _inactiveAccumTxQueue.erase(itr);
    itr = nextitr;

    widthToUse = std::max(width, txPtr->getWidth());
    heightToUse = std::max(height, txPtr->getHeight());

    txPtr->resize(widthToUse, heightToUse);

    // TODO(croot): clear the texture with the clear pbo before returning
    txPtr->copyPixelsFromPixelBuffer(clearPboPtr, 0, 0, width, height);

    rtn[i] = txPtr;
  }

  return rtn;
}

void QueryAccumTxPool::setAccumTxInactive(GLTexture2dShPtr& accumTx) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  _cleanupUnusedTxs();

  auto itr = _accumTxMap.find(accumTx);
  CHECK(itr != _accumTxMap.end());

  _accumTxMap.modify(itr, ChangeLastUsedTime());
  _inactiveAccumTxQueue.insert(dynamic_cast<const AccumTxContainer*>(itr->get()));
}

void QueryAccumTxPool::setAccumTxInactive(const std::vector<GLTexture2dShPtr>& txs) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  _cleanupUnusedTxs();

  for (auto& accumTx : txs) {
    auto itr = _accumTxMap.find(accumTx);
    CHECK(itr != _accumTxMap.end());

    _accumTxMap.modify(itr, ChangeLastUsedTime());
    _inactiveAccumTxQueue.insert(dynamic_cast<const AccumTxContainer*>(itr->get()));
  }
}

RenderAccumStats QueryAccumTxPool::_runExtentsPass(
    GLRendererShPtr& renderer,
    GLTexture2dShPtr& extentTx,
    const ::Rendering::GL::Resources::GLTexture2dShPtr& tx,
    const ::Rendering::GL::Resources::GLTexture2dArrayShPtr& txArray,
    bool calcStdDev) {
  CHECK(clearExtentsPboPtr);

  // flushing to make sure all commands from the previous passes are complete
  // to ensure that the accumulation buffers are updated properly
  glFlush();

  extentTx->copyPixelsFromPixelBuffer(clearExtentsPboPtr);

  if (tx) {
    RUNTIME_EX_ASSERT(extentsShaderPtr,
                      "Extents shader must be defined for computing the extents of a "
                      "non-composited buffer.");

    renderer->bindShader(extentsShaderPtr);
    extentsShaderPtr->setImageLoadStoreAttribute("inExtents", extentTx);

    extentsShaderPtr->setSamplerTextureImageUnit("inTxPixelCounter", GL_TEXTURE0);
    extentsShaderPtr->setSamplerAttribute("inTxPixelCounter", tx);
  } else if (txArray) {
    RUNTIME_EX_ASSERT(extentsArrShaderPtr,
                      "Extents Array shader must be defined for computing the extents of "
                      "a composited buffer.");

    renderer->bindShader(extentsArrShaderPtr);
    extentsArrShaderPtr->setImageLoadStoreAttribute("inExtents", extentTx);

    extentsArrShaderPtr->setSamplerTextureImageUnit("inTxArrayPixelCounter", GL_TEXTURE1);
    extentsArrShaderPtr->setSamplerAttribute("inTxArrayPixelCounter", txArray);
  }

  // TODO(croot): binding the vao here should still work as it has the
  // same vbo bindings as the accumulator2ndPassShader, but
  // this subverts the vao creation API, which implies a binding with
  // a specific shader, or does it?
  renderer->bindVertexArray(vao);
  renderer->drawVertexBuffers(GL_TRIANGLE_STRIP);

  if (calcStdDev) {
    // flushing to make sure all commands from the above extents pass complete
    // as we're using the extents texture here.
    // TODO(croot): It seems as tho we only need to do a glFlush() and not a glFinish()
    // here. Does that guarantee a sync here? Tests indicate so, but not 100%
    glFlush();

    if (tx) {
      RUNTIME_EX_ASSERT(stdDevShaderPtr,
                        "StdDev shader must be defined for computing the extents of a "
                        "non-composited buffer.");

      renderer->bindShader(stdDevShaderPtr);
      stdDevShaderPtr->setImageLoadStoreAttribute("inExtents", extentTx);

      stdDevShaderPtr->setSamplerTextureImageUnit("inTxPixelCounter", GL_TEXTURE0);
      stdDevShaderPtr->setSamplerAttribute("inTxPixelCounter", tx);
    } else if (txArray) {
      RUNTIME_EX_ASSERT(stdDevArrShaderPtr,
                        "Extents Array shader must be defined for computing the extents "
                        "of a composited buffer.");

      renderer->bindShader(stdDevArrShaderPtr);
      stdDevArrShaderPtr->setImageLoadStoreAttribute("inExtents", extentTx);

      stdDevArrShaderPtr->setSamplerTextureImageUnit("inTxArrayPixelCounter",
                                                     GL_TEXTURE1);
      stdDevArrShaderPtr->setSamplerAttribute("inTxArrayPixelCounter", txArray);
    }

    // TODO(croot): binding the vao here should still work as it has the
    // same vbo bindings as the accumulator2ndPassShader, but
    // this subverts the vao creation API, which implies a binding with
    // a specific shader, or does it?
    renderer->bindVertexArray(vao);
    renderer->drawVertexBuffers(GL_TRIANGLE_STRIP);
  }

  std::array<unsigned int, 5> extents({0, 0, 0, 0, 0});
  renderer->bindTexture2d(extentTx);
  renderer->getBoundTexture2dPixels(5, 1, GL_RED_INTEGER, GL_UNSIGNED_INT, &extents[0]);
  RenderAccumStats stats(extents);

#if 0
  std::cerr << "CROOT - the extents - min: " << stats.min << ", max: " << stats.max << ", allCnt: " << stats.count
            << ", numAccumPixels: " << stats.numpixels << ", mean: " << stats.avg << ", stdDev cnt: " << stats.sqdiffsum
            << ", variance: " << stats.variance << ", std dev: " << stats.stddev << std::endl;
#endif

  return stats;
}

std::pair<::Rendering::GL::Resources::GLTexture2dShPtr, RenderAccumStats>
QueryAccumTxPool::_getInactiveExtentsTxInternal(
    const ::Rendering::GL::Resources::GLTexture2dShPtr& tx,
    const ::Rendering::GL::Resources::GLTexture2dArrayShPtr& txArray,
    const bool calcStdDev) {
  // NOTE: the pool mutex must be locked before calling this function
  GLRendererShPtr renderer = _rendererPtr.lock();
  CHECK(renderer);
  GLTexture2dShPtr rtn;

  if (!clearExtentsPboPtr) {
    auto rsrcMgr = renderer->getResourceManager();

    static std::vector<uint32_t> initExtents({std::numeric_limits<uint32_t>::max(),
                                              std::numeric_limits<uint32_t>::min(),
                                              0,
                                              0,
                                              0,
                                              0});

    clearExtentsPboPtr = rsrcMgr->createPixelBuffer2d(
        5, 1, GL_RED_INTEGER, GL_UNSIGNED_INT, &initExtents[0]);
  }

  auto rsrcMgr = renderer->getResourceManager();
  auto shaderLib = renderer->getShaderLibrary();
  const std::string& vertSrc = shaderLib->get("Rendering/accumulator_passThru.vert");

  // TODO(scb): leaving the static versions of the frag shader in place for now,
  // instead of overly complicating the basic shader library integration.
  // This is a good basic use case for the higher level shader compiler system.
  if (tx && !extentsShaderPtr) {
    extentsShaderPtr =
        rsrcMgr->createShader(vertSrc, AccumulatorTx_FindExtents_frag::get(false));
    if (calcStdDev && !stdDevShaderPtr) {
      stdDevShaderPtr =
          rsrcMgr->createShader(vertSrc, AccumulatorTx_FindStdDev_frag::get(false));
    }
  } else if (txArray && !extentsArrShaderPtr) {
    extentsArrShaderPtr =
        rsrcMgr->createShader(vertSrc, AccumulatorTx_FindExtents_frag::get(true));
    if (calcStdDev && !stdDevArrShaderPtr) {
      stdDevArrShaderPtr =
          rsrcMgr->createShader(vertSrc, AccumulatorTx_FindStdDev_frag::get(true));
    }
  }

  if (!rectvbo) {
    CHECK(!vao && (extentsShaderPtr || extentsArrShaderPtr));
    auto rsrcMgr = renderer->getResourceManager();

    const bool useInt64 = renderer->queryDeviceCapability(
        ::Rendering::DeviceCapability::Int64VertexAttribs);
    auto bufferLayout =
        std::make_shared<::Rendering::GL::Resources::GLInterleavedBufferLayout>(useInt64);
    bufferLayout->addAttribute<float, 2>("pos");

    rectvbo = rsrcMgr->createVertexBuffer<float>(
        {-1.0, -1.0, 1.0, -1.0, -1.0, 1.0, 1.0, 1.0}, bufferLayout);
    if (tx) {
      renderer->bindShader(extentsShaderPtr);
    } else if (txArray) {
      renderer->bindShader(extentsArrShaderPtr);
    }
    vao = rsrcMgr->createVertexArray({{rectvbo, {}}});
  }

  if (_inactiveExtentTxQueue.size() == 0) {
    auto rsrcMgr = renderer->getResourceManager();
    auto samplingParams = ::Rendering::GL::Resources::GLTexture2dSampleProps(
        GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
    rtn = rsrcMgr->createTexture2d(
        5, 1, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, 1, samplingParams);
    _extentTxMap.emplace(new TxContainer(rtn));
  } else {
    rtn = _inactiveExtentTxQueue.front();
    _inactiveExtentTxQueue.pop_front();
  }

  return std::make_pair(rtn, _runExtentsPass(renderer, rtn, tx, txArray, calcStdDev));
}

std::pair<::Rendering::GL::Resources::GLTexture2dShPtr, RenderAccumStats>
QueryAccumTxPool::getInactiveExtentsTx(::Rendering::GL::Resources::GLTexture2dShPtr& tx,
                                       const bool calcStdDev) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  CHECK(_accumTxMap.find(tx) != _accumTxMap.end());

  return _getInactiveExtentsTxInternal(tx, nullptr, calcStdDev);
}

std::pair<::Rendering::GL::Resources::GLTexture2dShPtr, RenderAccumStats>
QueryAccumTxPool::getInactiveExtentsTx(
    const ::Rendering::GL::Resources::GLTexture2dArrayShPtr& txArray,
    const bool calcStdDev) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  return _getInactiveExtentsTxInternal(nullptr, txArray, calcStdDev);
}

void QueryAccumTxPool::setExtentsTxInactive(
    ::Rendering::GL::Resources::GLTexture2dShPtr& tx) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  auto itr = _extentTxMap.find(tx);
  CHECK(itr != _extentTxMap.end());

  _extentTxMap.modify(itr, ChangeLastUsedTime());

  // delete pbos that have been inactive for a while
  static const std::chrono::milliseconds maxIdleTime =
      std::chrono::milliseconds(300000);  // 5 minutes
  std::chrono::milliseconds cutoffTime = getCurrentTimeMS() - maxIdleTime;

  while (_inactiveExtentTxQueue.begin() != _inactiveExtentTxQueue.end()) {
    itr = _extentTxMap.find(_inactiveExtentTxQueue.front());
    CHECK(itr != _extentTxMap.end());

    if ((*itr)->lastUsedTime >= cutoffTime) {
      break;
    }

    _extentTxMap.erase(itr);
    _inactiveExtentTxQueue.pop_front();
  }

  _inactiveExtentTxQueue.push_back(tx);
}

void QueryAccumTxPool::resize(size_t width, size_t height) {
  size_t myWidth, myHeight;

  for (auto& item : _accumTxMap) {
    myWidth = std::max(width, item->tx->getWidth());
    myHeight = std::max(height, item->tx->getHeight());

    item->tx->resize(myWidth, myHeight);
  }
}

}  // namespace QueryRenderer
