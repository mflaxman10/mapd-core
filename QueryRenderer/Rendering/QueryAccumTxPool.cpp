#include "QueryAccumTxPool.h"
#include "QueryRenderCompositor.h"
#include "shaders/accumulatorTx_findExtents_frag.h"
#include "shaders/accumulatorTx_findStdDev_frag.h"

#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/RenderError.h>
#include <GfxDriver/ShaderCompiler/Builder.h>

#include <limits>

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::GL::GLTexture2dShPtr;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::GL::OpenGLContextShPtr;

bool QueryAccumTxPool::containerCmp(const AccumTxContainer* a,
                                    const AccumTxContainer* b) {
  return a->accumTxIdx < b->accumTxIdx;
}

const uint32_t QueryAccumTxPool::maxTextures = 500;

QueryAccumTxPool::QueryAccumTxPool(const size_t start_tx_width,
                                   const size_t start_tx_height,
                                   OpenGLContextShPtr& glContextPtr,
                                   QueryRenderCompositorShPtr compositorPtr)
    : _tx_width(start_tx_width)
    , _tx_height(start_tx_height)
    , _glContextWkPtr(glContextPtr)
    , _compositorPtr(compositorPtr)
    , _inactiveAccumTxQueue(&QueryAccumTxPool::containerCmp) {
  CHECK(glContextPtr);
}

QueryAccumTxPool::~QueryAccumTxPool() {
  if (_accumTxMap.size()) {
    auto compositor = _compositorPtr.lock();
    if (compositor) {
      compositor->unregisterAllAccumulatorTextures();
    }
    OpenGLContextShPtr glContextPtr = _glContextWkPtr.lock();
    if (glContextPtr) {
      // make the renderer active to delete all the resources
      // TODO(scb): get control of resource teardown. The owner of the shared resource
      // objects and pools needs to explictly trigger their destruction.
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(glContextPtr.get(), false);
    }
  }
}

void QueryAccumTxPool::_createTx(::GfxDriver::GL::GLResourceManagerShPtr& rsrcMgr,
                                 uint32_t width,
                                 uint32_t height,
                                 uint32_t idx,
                                 uint32_t numTextures) {
  RUNTIME_EX_ASSERT(_accumTxMap.size() < maxTextures,
                    "Max number of accumulation textures in pool reached!");
  auto samplingParams = ::GfxDriver::GL::GLTexture2dSampleProps(
      GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
  auto txPtr = rsrcMgr->createTexture2d(
      width, height, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, 1, samplingParams);
  auto txItr = _accumTxMap.emplace(new AccumTxContainer(txPtr, idx)).first;
  _inactiveAccumTxQueue.insert(dynamic_cast<const AccumTxContainer*>(txItr->get()));

  auto compositor = _compositorPtr.lock();
  if (compositor) {
    compositor->registerAccumulatorTexture(txPtr, idx, numTextures);
  }
}

void QueryAccumTxPool::_initialize(const uint32_t numTextures) {
  // NOTE: call of this function must lock the _poolMtx

  OpenGLContextShPtr glContextPtr = _glContextWkPtr.lock();
  CHECK(glContextPtr);
  auto rsrcMgr = glContextPtr->getResourceManager();
  auto itr = _inactiveAccumTxQueue.begin();
  for (uint32_t i = 0; i < numTextures; ++i) {
    while (itr != _inactiveAccumTxQueue.end() && (*itr)->accumTxIdx < i) {
      itr++;
    }

    if (itr == _inactiveAccumTxQueue.end()) {
      for (uint32_t j = i; j < numTextures; ++j) {
        _createTx(rsrcMgr, _tx_width, _tx_height, j, numTextures);
      }
      break;
    } else if ((*itr)->accumTxIdx > i) {
      _createTx(rsrcMgr, _tx_width, _tx_height, i, numTextures);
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
  auto compositor = _compositorPtr.lock();
  while (itr != _inactiveAccumTxQueue.end()) {
    if ((*itr)->lastUsedTime < cutoffTime) {
      auto accumItr = _accumTxMap.find((*itr)->tx);
      if (compositor) {
        compositor->unregisterAccumulatorTexture((*itr)->tx, (*itr)->accumTxIdx);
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

GLTexture2dShPtr QueryAccumTxPool::getInactiveAccumTx(uint32_t width, uint32_t height) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  CHECK_LE(width, _tx_width);
  CHECK_LE(height, _tx_height);

  GLTexture2dShPtr rtn;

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
  rtn->clearRegion(0, 0, width, height);

  return rtn;
}

std::vector<GLTexture2dShPtr> QueryAccumTxPool::getInactiveAccumTx(uint32_t width,
                                                                   uint32_t height,
                                                                   uint32_t numTextures) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  CHECK_LE(width, _tx_width);
  CHECK_LE(height, _tx_height);

  std::vector<GLTexture2dShPtr> rtn(numTextures);

  _initialize(numTextures);

  GLTexture2dShPtr txPtr;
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
    txPtr->clearRegion(0, 0, width, height);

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
    OpenGLContextShPtr& glContextPtr,
    GLTexture2dShPtr& extentTx,
    const ::GfxDriver::GL::GLTexture2dShPtr& tx,
    const ::GfxDriver::GL::GLTexture2dArrayShPtr& txArray,
    bool calcStdDev) {
  // flushing to make sure all commands from the previous passes are complete
  // to ensure that the accumulation buffers are updated properly
  glContextPtr->flush();

  static std::vector<uint32_t> initExtents({std::numeric_limits<uint32_t>::max(),
                                            std::numeric_limits<uint32_t>::min(),
                                            0,
                                            0,
                                            0,
                                            0});

  extentTx->uploadPixelsToTexture(
      5, 1, GL_RED_INTEGER, GL_UNSIGNED_INT, initExtents.data());

  if (tx) {
    RUNTIME_EX_ASSERT(extentsShaderPtr,
                      "Extents shader must be defined for computing the extents of a "
                      "non-composited buffer.");

    glContextPtr->bindShader(extentsShaderPtr);
    extentsShaderPtr->setImageLoadStoreAttribute("inExtents", extentTx);

    extentsShaderPtr->setSamplerTextureImageUnit("inTxPixelCounter", GL_TEXTURE0);
    extentsShaderPtr->setSamplerAttribute("inTxPixelCounter", tx);
  } else if (txArray) {
    RUNTIME_EX_ASSERT(extentsArrShaderPtr,
                      "Extents Array shader must be defined for computing the extents of "
                      "a composited buffer.");

    glContextPtr->bindShader(extentsArrShaderPtr);
    extentsArrShaderPtr->setImageLoadStoreAttribute("inExtents", extentTx);

    extentsArrShaderPtr->setSamplerTextureImageUnit("inTxArrayPixelCounter", GL_TEXTURE1);
    extentsArrShaderPtr->setSamplerAttribute("inTxArrayPixelCounter", txArray);
  }

  // TODO(croot): binding the vao here should still work as it has the
  // same vbo bindings as the accumulator2ndPassShader, but
  // this subverts the vao creation API, which implies a binding with
  // a specific shader, or does it?
  glContextPtr->bindVertexArray(vao);
  glContextPtr->drawVertexBuffers(GL_TRIANGLE_STRIP);

  if (calcStdDev) {
    // flushing to make sure all commands from the above extents pass complete
    // as we're using the extents texture here.
    // TODO(croot): It seems as tho we only need to do a glFlush() and not a glFinish()
    // here. Does that guarantee a sync here? Tests indicate so, but not 100%
    glContextPtr->flush();

    if (tx) {
      _buildStdDevShader(tx.get());
      CHECK(stdDevShaderPtr);
      glContextPtr->bindShader(stdDevShaderPtr);
      stdDevShaderPtr->setImageLoadStoreAttribute("inExtents", extentTx);
      stdDevShaderPtr->setSamplerTextureImageUnit("inTxPixelCounter", GL_TEXTURE0);
      stdDevShaderPtr->setSamplerAttribute("inTxPixelCounter", tx);
    } else if (txArray) {
      _buildStdDevShader(txArray.get());
      CHECK(stdDevArrShaderPtr);
      glContextPtr->bindShader(stdDevArrShaderPtr);
      stdDevArrShaderPtr->setImageLoadStoreAttribute("inExtents", extentTx);
      stdDevArrShaderPtr->setSamplerTextureImageUnit("inTxArrayPixelCounter",
                                                     GL_TEXTURE1);
      stdDevArrShaderPtr->setSamplerAttribute("inTxArrayPixelCounter", txArray);
    }

    // TODO(croot): binding the vao here should still work as it has the
    // same vbo bindings as the accumulator2ndPassShader, but
    // this subverts the vao creation API, which implies a binding with
    // a specific shader, or does it?
    glContextPtr->bindVertexArray(vao);
    glContextPtr->drawVertexBuffers(GL_TRIANGLE_STRIP);
  }

  std::array<unsigned int, 5> extents({0, 0, 0, 0, 0});
  glContextPtr->getTexture2dPixels(extentTx,
                                   5,
                                   1,
                                   GL_RED_INTEGER,
                                   GL_UNSIGNED_INT,
                                   sizeof(unsigned int) * extents.size(),
                                   extents.data());
  RenderAccumStats stats(extents);

#if 0
  std::cerr << "CROOT - the extents - min: " << stats.min << ", max: " << stats.max << ", allCnt: " << stats.count
            << ", numAccumPixels: " << stats.numpixels << ", mean: " << stats.avg << ", stdDev cnt: " << stats.sqdiffsum
            << ", variance: " << stats.variance << ", std dev: " << stats.stddev << std::endl;
#endif

  return stats;
}

void QueryAccumTxPool::_buildStdDevShader(const ::GfxDriver::GL::GLTexture2d* tx) {
  if (!stdDevShaderPtr) {
    auto glContextPtr = _glContextWkPtr.lock();
    CHECK(glContextPtr);
    auto rsrcMgr = glContextPtr->getResourceManager();
    const std::string& vertSrc = glContextPtr->getShaderBuilder()->getTemplate(
        "Rendering/accumulator_passThru.vert");
    stdDevShaderPtr =
        rsrcMgr->createShader(vertSrc, AccumulatorTx_FindStdDev_frag::get(false));
  }
}

void QueryAccumTxPool::_buildStdDevShader(
    const ::GfxDriver::GL::GLTexture2dArray* txArray) {
  if (!stdDevArrShaderPtr) {
    auto glContextPtr = _glContextWkPtr.lock();
    CHECK(glContextPtr);
    auto rsrcMgr = glContextPtr->getResourceManager();
    const std::string& vertSrc = glContextPtr->getShaderBuilder()->getTemplate(
        "Rendering/accumulator_passThru.vert");
    stdDevArrShaderPtr =
        rsrcMgr->createShader(vertSrc, AccumulatorTx_FindStdDev_frag::get(true));
  }
}

std::pair<::GfxDriver::GL::GLTexture2dShPtr, RenderAccumStats>
QueryAccumTxPool::_getInactiveExtentsTxInternal(
    const ::GfxDriver::GL::GLTexture2dShPtr& tx,
    const ::GfxDriver::GL::GLTexture2dArrayShPtr& txArray,
    const bool calcStdDev) {
  // NOTE: the pool mutex must be locked before calling this function
  OpenGLContextShPtr glContextPtr = _glContextWkPtr.lock();
  CHECK(glContextPtr);
  GLTexture2dShPtr rtn;

  auto rsrcMgr = glContextPtr->getResourceManager();
  const std::string& vertSrc = glContextPtr->getShaderBuilder()->getTemplate(
      "Rendering/accumulator_passThru.vert");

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
    auto rsrcMgr = glContextPtr->getResourceManager();
    auto bufferLayout = std::make_shared<::GfxDriver::GL::GLInterleavedBufferLayout>();
    bufferLayout->addAttribute<float, 2>("pos");

    rectvbo = rsrcMgr->createVertexBuffer<float>(
        {-1.0, -1.0, 1.0, -1.0, -1.0, 1.0, 1.0, 1.0}, bufferLayout);
    if (tx) {
      glContextPtr->bindShader(extentsShaderPtr);
    } else if (txArray) {
      glContextPtr->bindShader(extentsArrShaderPtr);
    }
    vao = rsrcMgr->createVertexArray({{rectvbo, {}}});
  }

  if (_inactiveExtentTxQueue.size() == 0) {
    auto rsrcMgr = glContextPtr->getResourceManager();
    auto samplingParams = ::GfxDriver::GL::GLTexture2dSampleProps(
        GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
    rtn = rsrcMgr->createTexture2d(
        5, 1, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, 1, samplingParams);
    _extentTxMap.emplace(new TxContainer(rtn));
  } else {
    rtn = _inactiveExtentTxQueue.front();
    _inactiveExtentTxQueue.pop_front();
  }

  return std::make_pair(rtn, _runExtentsPass(glContextPtr, rtn, tx, txArray, calcStdDev));
}

std::pair<::GfxDriver::GL::GLTexture2dShPtr, RenderAccumStats>
QueryAccumTxPool::getInactiveExtentsTx(::GfxDriver::GL::GLTexture2dShPtr& tx,
                                       const bool calcStdDev) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  CHECK(_accumTxMap.find(tx) != _accumTxMap.end());

  return _getInactiveExtentsTxInternal(tx, nullptr, calcStdDev);
}

std::pair<::GfxDriver::GL::GLTexture2dShPtr, RenderAccumStats>
QueryAccumTxPool::getInactiveExtentsTx(
    const ::GfxDriver::GL::GLTexture2dArrayShPtr& txArray,
    const bool calcStdDev) {
  std::lock_guard<std::mutex> pool_lock(_poolMtx);

  return _getInactiveExtentsTxInternal(nullptr, txArray, calcStdDev);
}

void QueryAccumTxPool::setExtentsTxInactive(::GfxDriver::GL::GLTexture2dShPtr& tx) {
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

  for (auto& item : _accumTxMap) {
    myWidth = std::max(width, item->tx->getWidth());
    myHeight = std::max(height, item->tx->getHeight());

    item->tx->resize(myWidth, myHeight);
  }
  _tx_width = width;
  _tx_height = height;
}

}  // namespace QueryRenderer
