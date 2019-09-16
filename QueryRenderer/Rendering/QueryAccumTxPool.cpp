#include "QueryRenderer/Rendering/QueryAccumTxPool.h"

#include <limits>

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Enums.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/Types.h"
#include "QueryRenderer/Rendering/QueryRenderCompositor.h"
#include "QueryRenderer/ResourceTracking.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::DeviceContext;
using ::GfxDriver::PixelFormat;
using ::GfxDriver::SamplerFilterMode;
using ::GfxDriver::SamplerWrapMode;
using ::GfxDriver::ShaderManager;
using ::GfxDriver::ShaderStage;
using ::GfxDriver::Texture2d;
using ::GfxDriver::Texture2dArray;
using ::GfxDriver::TextureSamplerState;
using ::GfxDriver::GL::OpenGLContext;
using ShaderBuilder = ::GfxDriver::ShaderManager::Builder;

bool QueryAccumTxPool::containerCmp(const AccumTxContainer* a,
                                    const AccumTxContainer* b) {
  return a->accumTxIdx < b->accumTxIdx;
}

const uint32_t QueryAccumTxPool::maxTextures = 500;

QueryAccumTxPool::QueryAccumTxPool(const size_t start_tx_width,
                                   const size_t start_tx_height,
                                   const DeviceContext& deviceContext,
                                   QueryRenderCompositor* compositorPtr,
                                   const ShaderManager& shaderMgr)
    : _tx_width(start_tx_width)
    , _tx_height(start_tx_height)
    , _deviceContext(deviceContext)
    , _rsrcMgr(OpenGLContext::getGLFromDevice(deviceContext)->getResourceManager())
    , _compositorPtr(compositorPtr)
    , _shaderMgr(shaderMgr)
    , _inactiveAccumTxQueue(&QueryAccumTxPool::containerCmp) {}

QueryAccumTxPool::~QueryAccumTxPool() {
  if (_accumTxMap.size()) {
    if (_compositorPtr) {
      _compositorPtr->unregisterAllAccumulatorTextures();
    }
  }
  DeviceContext::ContextGuard ctx_guard(&_deviceContext, false);
  for (auto& txContainer : _inactiveAccumTxQueue) {
    _rsrcMgr.destroyTexture2d(txContainer->tx);
  }
  for (auto& tx : _inactiveExtentTxQueue) {
    _rsrcMgr.destroyTexture2d(tx);
  }

  extentsMaterial = nullptr;
  stdDevMaterial = nullptr;
  extentsArrMaterial = nullptr;
  stdDevArrMaterial = nullptr;
}

void QueryAccumTxPool::_createTx(uint32_t width,
                                 uint32_t height,
                                 uint32_t idx,
                                 uint32_t numTextures) {
  RUNTIME_EX_ASSERT(_accumTxMap.size() < maxTextures,
                    "Max number of accumulation textures in pool reached!");
  auto txPtr =
      _rsrcMgr.createTexture2d(ResourceTrackingString("QueryAccumTxPool Texture"),
                               width,
                               height,
                               PixelFormat::kR32UI,
                               1,
                               TextureSamplerState(SamplerFilterMode::kNearest,
                                                   SamplerFilterMode::kNearest,
                                                   SamplerWrapMode::kClampEdge,
                                                   SamplerWrapMode::kClampEdge));
  auto txItr = _accumTxMap.emplace(new AccumTxContainer(txPtr, idx)).first;
  _inactiveAccumTxQueue.insert(dynamic_cast<const AccumTxContainer*>(txItr->get()));

  if (_compositorPtr) {
    _compositorPtr->registerAccumulatorTexture(txPtr, idx, numTextures);
  }
}

void QueryAccumTxPool::_initialize(const uint32_t numTextures) {
  // NOTE: call of this function must lock the _poolMtx
  auto itr = _inactiveAccumTxQueue.begin();
  for (uint32_t i = 0; i < numTextures; ++i) {
    while (itr != _inactiveAccumTxQueue.end() && (*itr)->accumTxIdx < i) {
      itr++;
    }

    if (itr == _inactiveAccumTxQueue.end()) {
      for (uint32_t j = i; j < numTextures; ++j) {
        _createTx(_tx_width, _tx_height, j, numTextures);
      }
      break;
    } else if ((*itr)->accumTxIdx > i) {
      _createTx(_tx_width, _tx_height, i, numTextures);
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
      _rsrcMgr.destroyTexture2d((*itr)->tx);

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

Texture2d* QueryAccumTxPool::getInactiveAccumTx(uint32_t width, uint32_t height) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  CHECK_LE(width, _tx_width);
  CHECK_LE(height, _tx_height);

  Texture2d* rtn = nullptr;

  _initialize(1);

  auto itr = _inactiveAccumTxQueue.begin();
  CHECK(itr != _inactiveAccumTxQueue.end() && (*itr)->accumTxIdx == 0);

  rtn = (*itr)->tx;
  _inactiveAccumTxQueue.erase(itr);

  // What if the consumer of the texture resizes it outside of here?
  // Should we check that here? Currently that isn't done, but what if
  // the consumer does that?
  CHECK_EQ(rtn->getWidth(), _tx_width);
  CHECK_EQ(rtn->getHeight(), _tx_height);

  // TODO(croot): clear the texture with the clear pbo before returning
  rtn->clearRegion(0, 0, width, height, PixelFormat::kR32UI);

  return rtn;
}

std::vector<Texture2d*> QueryAccumTxPool::getInactiveAccumTx(uint32_t width,
                                                             uint32_t height,
                                                             uint32_t numTextures) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  CHECK_LE(width, _tx_width);
  CHECK_LE(height, _tx_height);

  std::vector<Texture2d*> rtn(numTextures);

  _initialize(numTextures);

  Texture2d* txPtr = nullptr;
  decltype(_inactiveAccumTxQueue)::iterator itr, nextitr;
  itr = _inactiveAccumTxQueue.begin();

  for (uint32_t i = 0; i < numTextures; ++i) {
    while (itr != _inactiveAccumTxQueue.end() && (*itr)->accumTxIdx < i) {
      itr++;
    }
    CHECK(itr != _inactiveAccumTxQueue.end() && (*itr)->accumTxIdx == i);

    txPtr = (*itr)->tx;

    nextitr = itr;
    nextitr++;
    _inactiveAccumTxQueue.erase(itr);
    itr = nextitr;

    // What if the consumer of the texture resizes it outside of here?
    // Should we check that here? Currently that isn't done, but what if
    // the consumer does that?
    CHECK_EQ(txPtr->getWidth(), _tx_width);
    CHECK_EQ(txPtr->getHeight(), _tx_height);

    // TODO(croot): clear the texture before returning
    txPtr->clearRegion(0, 0, width, height, PixelFormat::kR32UI);

    rtn[i] = txPtr;
  }

  return rtn;
}

void QueryAccumTxPool::setAccumTxInactive(Texture2d* accumTx) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  _cleanupUnusedTxs();

  auto itr = _accumTxMap.find(accumTx);
  CHECK(itr != _accumTxMap.end());

  _accumTxMap.modify(itr, ChangeLastUsedTime());
  _inactiveAccumTxQueue.insert(dynamic_cast<const AccumTxContainer*>(itr->get()));
}

void QueryAccumTxPool::setAccumTxInactive(const std::vector<Texture2d*>& txs) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  _cleanupUnusedTxs();

  for (auto& accumTx : txs) {
    auto itr = _accumTxMap.find(accumTx);
    CHECK(itr != _accumTxMap.end());

    _accumTxMap.modify(itr, ChangeLastUsedTime());
    _inactiveAccumTxQueue.insert(dynamic_cast<const AccumTxContainer*>(itr->get()));
  }
}

RenderAccumStats QueryAccumTxPool::_runExtentsPass(Texture2d* extentTx,
                                                   const Texture2d* tx,
                                                   const Texture2dArray* txArray,
                                                   bool calcStdDev) {
  auto glContext = OpenGLContext::getGLFromDevice(_deviceContext);
  // flushing to make sure all commands from the previous passes are complete
  // to ensure that the accumulation buffers are updated properly
  glContext->flush();

  static std::vector<uint32_t> initExtents({std::numeric_limits<uint32_t>::max(),
                                            std::numeric_limits<uint32_t>::min(),
                                            0,
                                            0,
                                            0,
                                            0});

  extentTx->setPixels(5, 1, PixelFormat::kR32UI, initExtents.data());

  if (tx) {
    RUNTIME_EX_ASSERT(extentsMaterial,
                      "Extents shader must be defined for computing the extents of a "
                      "non-composited buffer.");

    glContext->bindMaterial(extentsMaterial);
    extentsMaterial->setImageLoadStoreAttribute("inExtents", extentTx);

    extentsMaterial->setSamplerTextureImageUnit("inTxPixelCounter", 0);
    extentsMaterial->setSamplerAttribute("inTxPixelCounter", tx);
  } else if (txArray) {
    RUNTIME_EX_ASSERT(extentsArrMaterial,
                      "Extents Array shader must be defined for computing the extents of "
                      "a composited buffer.");

    glContext->bindMaterial(extentsArrMaterial);
    extentsArrMaterial->setImageLoadStoreAttribute("inExtents", extentTx);

    extentsArrMaterial->setSamplerTextureImageUnit("inTxArrayPixelCounter", 1);
    extentsArrMaterial->setSamplerAttribute("inTxArrayPixelCounter", txArray);
  }

  glContext->drawFullscreenQuad();

  if (calcStdDev) {
    // flushing to make sure all commands from the above extents pass complete
    // as we're using the extents texture here.
    glContext->flush();

    if (tx) {
      CHECK(stdDevMaterial);
      RUNTIME_EX_ASSERT(stdDevMaterial,
                        "StdDev shader must be defined for computing standard deviation "
                        "of a non-composited buffer.");
      glContext->bindMaterial(stdDevMaterial);
      stdDevMaterial->setImageLoadStoreAttribute("inExtents", extentTx);
      stdDevMaterial->setSamplerTextureImageUnit("inTxPixelCounter", 0);
      stdDevMaterial->setSamplerAttribute("inTxPixelCounter", tx);
    } else if (txArray) {
      CHECK(stdDevArrMaterial);
      RUNTIME_EX_ASSERT(stdDevArrMaterial,
                        "StdDev Array shader must be defined for computing standard "
                        "deviation of a non-composited buffer.");
      glContext->bindMaterial(stdDevArrMaterial);
      stdDevArrMaterial->setImageLoadStoreAttribute("inExtents", extentTx);
      stdDevArrMaterial->setSamplerTextureImageUnit("inTxArrayPixelCounter", 1);
      stdDevArrMaterial->setSamplerAttribute("inTxArrayPixelCounter", txArray);
    }

    glContext->drawFullscreenQuad();
  }

  std::array<unsigned int, 5> extents({0, 0, 0, 0, 0});
  extentTx->getPixels(
      5, 1, PixelFormat::kR32UI, extents.data(), sizeof(unsigned int) * extents.size());
  RenderAccumStats stats(extents);

#if 0
  std::cerr << "CROOT - the extents - min: " << stats.min << ", max: " << stats.max << ", allCnt: " << stats.count
            << ", numAccumPixels: " << stats.numpixels << ", mean: " << stats.avg << ", stdDev cnt: " << stats.sqdiffsum
            << ", variance: " << stats.variance << ", std dev: " << stats.stddev << std::endl;
#endif

  return stats;
}

std::pair<Texture2d*, RenderAccumStats> QueryAccumTxPool::_getInactiveExtentsTxInternal(
    const Texture2d* tx,
    const Texture2dArray* txArray,
    const bool calcStdDev) {
  // NOTE: the pool mutex must be locked before calling this function
  Texture2d* rtn = nullptr;
  if (tx && !extentsMaterial) {
    // TODO(scb): These can also just be stored as pre-baked spirv.
    auto extents_builders =
        _shaderMgr.createBuilderVector({{"Rendering/fullScreenTriangle.vert"},
                                        {"Rendering/accumulatorTx_findExtents.frag"}});

    extents_builders[1]->prependTemplate("Rendering/accumulatorTx_singleValFunc.glsl");
    extentsMaterial = _rsrcMgr.createMaterial("Accum Extents", extents_builders);

    CHECK(!stdDevMaterial);
    auto stddev_builders =
        _shaderMgr.createBuilderVector({{"Rendering/fullScreenTriangle.vert"},
                                        {"Rendering/accumulatorTx_findStdDev.frag"}});

    stddev_builders[1]->prependTemplate("Rendering/accumulatorTx_singleValFunc.glsl");
    stdDevMaterial = _rsrcMgr.createMaterial("Accum StdDev", stddev_builders);
  } else if (txArray && !extentsArrMaterial) {
    auto extents_builders =
        _shaderMgr.createBuilderVector({{"Rendering/fullScreenTriangle.vert"},
                                        {"Rendering/accumulatorTx_findExtents.frag"}});

    extents_builders[1]->prependTemplate("Rendering/accumulatorTx_arrayValFunc.glsl");
    extentsArrMaterial = _rsrcMgr.createMaterial("Accum Extents Array", extents_builders);

    CHECK(!stdDevArrMaterial);
    auto stddev_builders =
        _shaderMgr.createBuilderVector({{"Rendering/fullScreenTriangle.vert"},
                                        {"Rendering/accumulatorTx_findStdDev.frag"}});

    stddev_builders[1]->prependTemplate("Rendering/accumulatorTx_arrayValFunc.glsl");
    stdDevArrMaterial = _rsrcMgr.createMaterial("Accum StdDev Array", stddev_builders);
  }

  if (_inactiveExtentTxQueue.size() == 0) {
    rtn = _rsrcMgr.createTexture2d(ResourceTrackingString("QueryAccumTxPool Extents"),
                                   5,
                                   1,
                                   PixelFormat::kR32UI,
                                   1,
                                   TextureSamplerState(SamplerFilterMode::kNearest,
                                                       SamplerFilterMode::kNearest,
                                                       SamplerWrapMode::kClampEdge,
                                                       SamplerWrapMode::kClampEdge));
    _extentTxMap.emplace(new TxContainer(rtn));
  } else {
    rtn = _inactiveExtentTxQueue.front();
    _inactiveExtentTxQueue.pop_front();
  }

  return std::make_pair(rtn, _runExtentsPass(rtn, tx, txArray, calcStdDev));
}

std::pair<Texture2d*, RenderAccumStats> QueryAccumTxPool::runExtentsPass(
    Texture2d* tx,
    const bool calcStdDev) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  CHECK(_accumTxMap.find(tx) != _accumTxMap.end());

  return _getInactiveExtentsTxInternal(tx, nullptr, calcStdDev);
}

std::pair<Texture2d*, RenderAccumStats> QueryAccumTxPool::runExtentsPass(
    const Texture2dArray* txArray,
    const bool calcStdDev) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  return _getInactiveExtentsTxInternal(nullptr, txArray, calcStdDev);
}

void QueryAccumTxPool::setExtentsTxInactive(Texture2d* tx) {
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

void QueryAccumTxPool::resize(uint32_t width, uint32_t height) {
  uint32_t myWidth, myHeight;

  std::lock_guard<std::mutex> pool_lock(_poolMtx);
  DeviceContext::ContextGuard ctx_guard(&_deviceContext, true);

  for (auto& item : _accumTxMap) {
    myWidth = std::max(width, item->tx->getWidth());
    myHeight = std::max(height, item->tx->getHeight());

    item->tx->resize(myWidth, myHeight);
  }
  _tx_width = width;
  _tx_height = height;
}

}  // namespace QueryRenderer
