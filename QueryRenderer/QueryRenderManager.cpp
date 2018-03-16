#include "QueryRenderManager.h"
#include "QueryRenderer.h"
#include "Utils/TimeUtils.h"
#include "Rendering/QueryRenderSMAAPass.h"
#include <Rendering/WindowManager.h>
#include <Rendering/Settings/WindowSettings.h>
#include <Rendering/Settings/RendererSettings.h>
#include <Rendering/Renderer/GL/Types.h>
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <QueryEngine/Execute.h>
#include <Shared/scope.h>

#include <glbinding/gl/types.h>

#ifdef HAVE_BLOSC
#include <blosc.h>
#endif

#include <unordered_map>
#include <boost/lambda/lambda.hpp>

#include "rapidjson/error/en.h"

using namespace gl;  // note, we need to do this before importing from cudaGL.h

#ifdef HAVE_CUDA
#include <cuda.h>
#include <cudaGL.h>
#else
#include <Shared/nocuda.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

using ::Rendering::Settings::WindowSettings;
using ::Rendering::Settings::RendererSettings;

using ::Rendering::Settings::IntConstant;
using ::Rendering::Settings::IntSetting;
using ::Rendering::Settings::StrSetting;

using ::Rendering::GL::GLRenderer;
using ::Rendering::GL::GLRendererShPtr;
using ::Rendering::GL::GLResourceManagerShPtr;

class QueryRenderManager::RenderCmdQueue {
 public:
  typedef std::function<void()> RenderFunc;
  typedef std::function<void()> CleanupFunc;
  RenderCmdQueue() : _curr_cmd_id(-1), _alive(true), _stopped(false) {}
  ~RenderCmdQueue() {
    if (_alive) {
      stop();
    }
  }

  void runCommand(RenderFunc f, CleanupFunc cleanf = nullptr) {
    CHECK(!_stopped);
    ssize_t cmd_id(-1);
    {
      std::lock_guard<std::mutex> lock(_start_cmd_mtx);
      cmd_id = ++_curr_cmd_id;
      _cmd_queue.emplace_back(f, cleanf, cmd_id);
    }
    _start_cmd_condv.notify_one();

    std::unique_lock<std::mutex> lock(_end_cmd_mtx);
    _end_cmd_condv.wait(lock, [this, &cmd_id] { return _finished_cmd.id == cmd_id || !_alive; });
    if (_alive && _finished_cmd.err) {
      throw * _finished_cmd.err;
    }
  }

  void stop() {
    if (_alive || !_stopped) {
      _alive = false;
      _end_cmd_condv.notify_all();
      _start_cmd_condv.notify_all();

      std::unique_lock<std::mutex> lock(_stopping_mtx);
      _stopping_condv.wait(lock, [this] { return _stopped; });
    }
  }

 private:
  struct RenderCommand {
    RenderFunc func;
    CleanupFunc cleanfunc;
    ssize_t id;
    std::shared_ptr<std::runtime_error> err;

    RenderCommand() : id(-1) {}
    RenderCommand(RenderFunc f, CleanupFunc cf, const ssize_t i) : func(f), cleanfunc(cf), id(i) {}
  };

  std::list<RenderCommand> _cmd_queue;
  std::mutex _start_cmd_mtx;
  std::condition_variable _start_cmd_condv;

  ssize_t _curr_cmd_id;
  RenderCommand _finished_cmd;
  std::mutex _end_cmd_mtx;
  std::condition_variable _end_cmd_condv;

  std::mutex _stopping_mtx;
  std::condition_variable _stopping_condv;

  bool _alive;
  bool _stopped;

  RenderCommand getNextRenderCommand() {
    std::unique_lock<std::mutex> lock(_start_cmd_mtx);
    _start_cmd_condv.wait(lock, [this] { return _cmd_queue.size() || !_alive; });
    if (!_alive) {
      return RenderCommand();
    }
    auto rtn = _cmd_queue.front();
    _cmd_queue.pop_front();
    return rtn;
  }

  void addFinishedCommand(const RenderCommand& cmd) {
    {
      std::lock_guard<std::mutex> lock(_end_cmd_mtx);
      _finished_cmd = cmd;
    }
    _end_cmd_condv.notify_one();
  }

  void setStopped() {
    {
      std::lock_guard<std::mutex> lock(_stopping_mtx);
      _stopped = true;
    }
    _stopping_condv.notify_one();
  }

  friend class RenderCmdExecutor;
};

class QueryRenderManager::RenderCmdExecutor {
 public:
  RenderCmdExecutor(const std::shared_ptr<RenderCmdQueue>& command_queue) : _cmd_queue(command_queue), _alive(true) {
    CHECK(_cmd_queue);
    std::thread t1(&RenderCmdExecutor::start, this);
    _thread_id = t1.get_id();
    t1.detach();
  }
  ~RenderCmdExecutor() { _cmd_queue->stop(); }

  const std::thread::id getId() const { return _thread_id; }
  bool isAlive() const { return _alive; }

 private:
  std::shared_ptr<RenderCmdQueue> _cmd_queue;
  std::thread::id _thread_id;
  bool _alive;

  void start() {
    ScopeGuard thread_exit = [this] {
      if (_alive) {
        CHECK(false) << "Render thread exited abnormally";
        _alive = false;
      }
      _cmd_queue->setStopped();
    };
    while (true) {
      auto cmd = _cmd_queue->getNextRenderCommand();
      if (!cmd.func) {
        break;
      }
      try {
        ScopeGuard unset_renderer = [&cmd] {
          ::Rendering::GL::GLRenderer* renderer = ::Rendering::GL::GLRenderer::getCurrentThreadRenderer();
          if (renderer) {
            renderer->makeInactive();
          }
          if (cmd.cleanfunc) {
            cmd.cleanfunc();
          }
        };
        cmd.func();
      } catch (const std::exception& e) {
        cmd.err.reset(new std::runtime_error(e.what()));
      }
      _cmd_queue->addFinishedCommand(cmd);
    }
    LOG(INFO) << "Render thread exited normally";
    _alive = false;
  }
};

namespace {
void runInternalExternalRenderCommand(QueryRenderManager::RenderCmdQueue& rndrCmdQueue,
                                      QueryRenderManager::RenderCmdExecutor& rndrCmdExecutor,
                                      QueryRenderManager::RenderCmdQueue::RenderFunc func,
                                      QueryRenderManager::RenderCmdQueue::CleanupFunc cleanFunc = nullptr) {
  if (std::this_thread::get_id() == rndrCmdExecutor.getId()) {
    ScopeGuard reset_renderer = [cleanFunc] {
      ::Rendering::GL::GLRenderer* renderer = ::Rendering::GL::GLRenderer::getCurrentThreadRenderer();
      if (renderer) {
        renderer->makeInactive();
      }

      if (cleanFunc) {
        cleanFunc();
      }
    };
    func();
  } else {
    rndrCmdQueue.runCommand(func);
  }
}

LineBufferPtrs createTheLineTableBuffers(const std::string& data_table_name,
                                         const LineTableByteData& tableByteData,
                                         const RootPerGpuDataShPtr& perGpuData) {
  LineBufferPtrs rtn;

  // Create the temporary wk pointers and get allocations
  auto itr = perGpuData->_tmpLineBufferWkPtrMap.find(data_table_name);
  RUNTIME_EX_ASSERT(
      itr == perGpuData->_tmpLineBufferWkPtrMap.end(),
      "Line buffers for data table \"" + data_table_name + "\" already allocated. Possible failed line render.");
  perGpuData->_tmpLineBufferWkPtrMap.insert(std::make_pair(data_table_name, TmpLineBufferWkPtrs()));
  auto& tmpLineBufferWkPtrs = perGpuData->_tmpLineBufferWkPtrMap[data_table_name];

  if (tableByteData.numVertexBytes > 0) {
    tmpLineBufferWkPtrs.verts = perGpuData->vboBufferPoolPtr->getInactiveRsrc(tableByteData.numVertexBytes);
    rtn.verts = tmpLineBufferWkPtrs.verts.lock();
    CHECK(rtn.verts);
  }

  if (tableByteData.numIndexBytes > 0) {
    tmpLineBufferWkPtrs.indices = perGpuData->iboBufferPoolPtr->getInactiveRsrc(tableByteData.numIndexBytes);
    rtn.indices = tmpLineBufferWkPtrs.indices.lock();
    CHECK(rtn.indices);
  }

  if (tableByteData.numRowDataBytes > 0) {
    tmpLineBufferWkPtrs.perRowData = perGpuData->ssboBufferPoolPtr->getInactiveRsrc(tableByteData.numRowDataBytes);
    rtn.perRowData = tmpLineBufferWkPtrs.perRowData.lock();
    CHECK(rtn.perRowData);
  }

  if (tableByteData.numIndirectVertexBytes > 0) {
    tmpLineBufferWkPtrs.indirectVertexStruct =
        perGpuData->indvboBufferPoolPtr->getInactiveRsrc(tableByteData.numIndirectVertexBytes);
    rtn.indirectVertexStruct = tmpLineBufferWkPtrs.indirectVertexStruct.lock();
    CHECK(rtn.indirectVertexStruct);
  }

  if (tableByteData.numIndirectIndexBytes > 0) {
    tmpLineBufferWkPtrs.indirectIndexStruct =
        perGpuData->indiboBufferPoolPtr->getInactiveRsrc(tableByteData.numIndirectIndexBytes);
    rtn.indirectIndexStruct = tmpLineBufferWkPtrs.indirectIndexStruct.lock();
    CHECK(rtn.indirectIndexStruct);
  }

  return rtn;
}

void setTheLineTableBuffersReadyForRender(const LineBufferPtrs& lineBufferShPtrs,
                                          const QueryDataLayoutShPtr& ssboLayoutPtr,
                                          const QueryDataLayoutShPtr& vertLayoutPtr,
                                          const std::set<std::string>& supportedExtensions) {
  // NOTE: it is assumed that all bytes allocated are used
  if (lineBufferShPtrs.verts) {
    auto usedBytes = lineBufferShPtrs.verts->getNumBytes();
    lineBufferShPtrs.verts->updatePostQuery(usedBytes);

    if (vertLayoutPtr) {
      lineBufferShPtrs.verts->setBufferLayout(vertLayoutPtr->convertToBufferLayout(supportedExtensions), usedBytes, 0);
    }
  }

  if (lineBufferShPtrs.perRowData) {
    auto usedBytes = lineBufferShPtrs.perRowData->getNumBytes();
    lineBufferShPtrs.perRowData->updatePostQuery(usedBytes);

    if (ssboLayoutPtr) {
      lineBufferShPtrs.perRowData->setBufferLayout(
          ssboLayoutPtr->convertToSSBOLayout(supportedExtensions), usedBytes, 0);
    }
  }

  if (lineBufferShPtrs.indices) {
    lineBufferShPtrs.indices->updatePostQuery(lineBufferShPtrs.indices->getNumBytes());
  }

  if (lineBufferShPtrs.indirectVertexStruct) {
    lineBufferShPtrs.indirectVertexStruct->updatePostQuery(lineBufferShPtrs.indirectVertexStruct->getNumBytes());
  }

  if (lineBufferShPtrs.indirectIndexStruct) {
    lineBufferShPtrs.indirectVertexStruct->updatePostQuery(lineBufferShPtrs.indirectVertexStruct->getNumBytes());
  }
}

PolyBufferPtrs createThePolyTableBuffers(const std::string& data_table_name,
                                         const PolyTableByteData& tableByteData,
                                         const RootPerGpuDataShPtr& perGpuData) {
  PolyBufferPtrs rtn;

  // Create the temporary wk pointers and get allocations
  auto itr = perGpuData->_tmpPolyBufferWkPtrMap.find(data_table_name);
  RUNTIME_EX_ASSERT(
      itr == perGpuData->_tmpPolyBufferWkPtrMap.end(),
      "Poly buffers for data table \"" + data_table_name + "\" already allocated. Possible failed poly render.");
  perGpuData->_tmpPolyBufferWkPtrMap.insert(std::make_pair(data_table_name, TmpPolyBufferWkPtrs()));
  auto& tmpPolyBufferWkPtrs = perGpuData->_tmpPolyBufferWkPtrMap[data_table_name];

  if (tableByteData.numVertBytes > 0) {
    tmpPolyBufferWkPtrs.verts = perGpuData->vboBufferPoolPtr->getInactiveRsrc(tableByteData.numVertBytes);
    rtn.verts = tmpPolyBufferWkPtrs.verts.lock();
    CHECK(rtn.verts);
  }

  if (tableByteData.numLineLoopBytes > 0) {
    tmpPolyBufferWkPtrs.lineDrawStruct =
        perGpuData->indvboBufferPoolPtr->getInactiveRsrc(tableByteData.numLineLoopBytes);
    rtn.lineDrawStruct = tmpPolyBufferWkPtrs.lineDrawStruct.lock();
    CHECK(rtn.lineDrawStruct);
  }

  if (tableByteData.numPolyBytes > 0) {
    tmpPolyBufferWkPtrs.polyDrawStruct =
        perGpuData->indvboBufferPoolPtr->getInactiveRsrc(tableByteData.numPolyBytes);
    rtn.polyDrawStruct = tmpPolyBufferWkPtrs.polyDrawStruct.lock();
    CHECK(rtn.polyDrawStruct);
  }

  if (tableByteData.numBoundsBytes > 0) {
    tmpPolyBufferWkPtrs.boundsDrawStruct =
        perGpuData->indvboBufferPoolPtr->getInactiveRsrc(tableByteData.numBoundsBytes);
    rtn.boundsDrawStruct = tmpPolyBufferWkPtrs.boundsDrawStruct.lock();
    CHECK(rtn.boundsDrawStruct);
  }

  if (tableByteData.numDataBytes > 0) {
    tmpPolyBufferWkPtrs.perRowData = perGpuData->ssboBufferPoolPtr->getInactiveRsrc(tableByteData.numDataBytes);
    rtn.perRowData = tmpPolyBufferWkPtrs.perRowData.lock();
    CHECK(rtn.perRowData);
  }

  return rtn;
}

void setThePolyTableRowsAndPolysPerRenderGroup(const std::string& data_table_name,
                                               const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup,
                                               const RootPerGpuDataShPtr& perGpuData) {
  // capture the rowsAndPolysPerRenderGroup data for this data table
  auto itr = perGpuData->_tmpRowsAndPolysPerRenderGroupMap.find(data_table_name);
  RUNTIME_EX_ASSERT(
      itr == perGpuData->_tmpRowsAndPolysPerRenderGroupMap.end(),
      "RowsAndPolysPerRenderGroup for data table \"" + data_table_name + "\" already allocated. Possible failed poly render.");
  // store in the temp table; this takes a copy but it will be std::move'd from here into the BQPDT PerGpuData later
  perGpuData->_tmpRowsAndPolysPerRenderGroupMap.insert(std::make_pair(data_table_name, rowsAndPolysPerRenderGroup));
}

void setThePolyTableBuffersReadyForRender(const PolyBufferPtrs& polyBufferShPtrs,
                                          const QueryDataLayoutShPtr& vertLayoutPtr,
                                          const QueryDataLayoutShPtr& ssboLayoutPtr,
                                          const std::set<std::string>& supportedExtensions) {
  // NOTE: it is assumed that all bytes allocated are used
  if (polyBufferShPtrs.verts) {
    auto usedBytes = polyBufferShPtrs.verts->getNumBytes();
    polyBufferShPtrs.verts->updatePostQuery(usedBytes);

    if (vertLayoutPtr) {
      polyBufferShPtrs.verts->setBufferLayout(vertLayoutPtr->convertToBufferLayout(supportedExtensions), usedBytes, 0);
    }
  }

  if (polyBufferShPtrs.perRowData) {
    auto usedBytes = polyBufferShPtrs.perRowData->getNumBytes();
    polyBufferShPtrs.perRowData->updatePostQuery(usedBytes);

    if (ssboLayoutPtr) {
      polyBufferShPtrs.perRowData->setBufferLayout(
          ssboLayoutPtr->convertToSSBOLayout(supportedExtensions), usedBytes, 0);
    }
  }

  if (polyBufferShPtrs.lineDrawStruct) {
    polyBufferShPtrs.lineDrawStruct->updatePostQuery(polyBufferShPtrs.lineDrawStruct->getNumBytes());
  }

  if (polyBufferShPtrs.polyDrawStruct) {
    polyBufferShPtrs.polyDrawStruct->updatePostQuery(polyBufferShPtrs.polyDrawStruct->getNumBytes());
  }

  if (polyBufferShPtrs.boundsDrawStruct) {
    polyBufferShPtrs.boundsDrawStruct->updatePostQuery(polyBufferShPtrs.boundsDrawStruct->getNumBytes());
  }
}

}  // namespace

// NOTE: AGGREGATOR_NODE_IDX = 2^12 - 2. This is the max number for 12 bits that we reserver for the node ids when
// rendering, but we need to support -1 (see NON_DISTRIBUTED_NODE_IDX below and we +1 the id in the shaders), so we
// support [-1,4094], or [-1, 2^12-2])
const int16_t QueryRenderManager::AGGREGATOR_NODE_IDX = 4094;
const int64_t QueryRenderManager::NON_DISTRIBUTED_NODE_IDX = -1;

const std::chrono::milliseconds QueryRenderManager::maxWidgetIdleTime =
    std::chrono::milliseconds(300000);  // 5 minutes, in ms

QueryRenderManager::SessionData::SessionData(const std::string& userId, int widgetId, QueryRenderer* newRenderer)
    : userId(userId), widgetId(widgetId), renderer(newRenderer) {
  lastRenderTime = getCurrentTimeMS();
}

QueryRenderManager::ChangeLastRenderTime::ChangeLastRenderTime() {
  new_time = getCurrentTimeMS();
}

void QueryRenderManager::ChangeLastRenderTime::operator()(SessionData& sd) {
  sd.lastRenderTime = new_time;
}

QueryRenderManager::QueryRenderManager(CudaMgr_Namespace::CudaMgr* cudaMgr,
                                       int numGpus,
                                       int startGpu,
                                       const size_t renderMemBytes,
                                       const size_t renderPolyCacheBytes,
                                       const size_t renderCacheLimit,
                                       const size_t numSamples)
    : _cudaMgr(cudaMgr),
      _renderMemBytes(renderMemBytes),
      _gpuCache(new RootCache(numSamples)),
      _rendererMap(),
      _activeItr(_rendererMap.end()),
      _renderCacheLimit(renderCacheLimit),
      _rndrCmdQueue(new RenderCmdQueue()),
      _rndrCmdExecutor(new RenderCmdExecutor(_rndrCmdQueue)) {
  // NOTE: this constructor needs to be used on the main thread as that is a requirement
  // for a window manager instance.
  ::Rendering::WindowManager windowMgr;
#ifdef HAVE_BLOSC
  // Initialize the blosc compressor that is used to compress distributed rendered
  // data
  // TODO(croot): if blosc is useful in a more general sense, then move this
  // into the main MapDServer or MapDHandler code
  blosc_init();
#endif
  _initialize(windowMgr, numGpus, startGpu, renderMemBytes, renderPolyCacheBytes, numSamples);
}

QueryRenderManager::~QueryRenderManager() {
#ifdef HAVE_BLOSC
  blosc_destroy();
#endif
}

void QueryRenderManager::_initialize(Rendering::WindowManager& windowMgr,
                                     int numGpus,
                                     int startGpu,
                                     const size_t renderMemBytes,
                                     const size_t renderPolyCacheBytes,
                                     const size_t numSamples) {
#ifdef HAVE_CUDA
  CHECK(_cudaMgr);
  unsigned int cudaDeviceCount;
  std::vector<CUdevice> cudaDevices(32);
#endif

  int maxNumGpus = windowMgr.getNumGpus();

  if (numGpus <= 0) {
    numGpus = maxNumGpus - startGpu;
    startGpu = 0;  // if using all available gpus, we must start on gpu 0
  } else {
    RUNTIME_EX_ASSERT(startGpu < maxNumGpus,
                      "QueryRenderManager initialization - Invalid start GPU: " + std::to_string(startGpu) +
                          ". There is only " + std::to_string(maxNumGpus) + " GPU" + (maxNumGpus > 1 ? "s" : "") +
                          " available.");
    RUNTIME_EX_ASSERT(numGpus <= maxNumGpus,
                      "QueryRenderManager initialization is requesting the use of " + std::to_string(numGpus) + "GPU" +
                          (maxNumGpus > 1 ? "s" : "") + " but only " + std::to_string(maxNumGpus) +
                          " are available for rendering.");
  }

  if (_cudaMgr) {
    RUNTIME_EX_ASSERT(numGpus <= static_cast<int>(_cudaMgr->deviceProperties.size()),
                      "There's a synchronization issue between CUDA/GL devices. CudaMgr num devices: " +
                          std::to_string(_cudaMgr->deviceProperties.size()) +
                          ", num GL devices: " + std::to_string(numGpus));
  }

  int defaultWidth = 1024, defaultHeight = 1024;  // TODO(croot): expose as a static somewhere?

  // setup the window settings
  WindowSettings windowSettings;
  windowSettings.setViewport(0, 0, defaultWidth, defaultHeight);

  // use a pbuffer as the draw type. This will essentiall create an offline window
  // that isn't dependent on a window server.
  windowSettings.setIntSetting(IntSetting::DRAWABLE_TYPE, IntConstant::PBUFFER);
  std::string windowName = "QueryRenderer on GPU ";

  // create renderer settings that will be compatible with the window's settings.
  RendererSettings rendererSettings(windowSettings);

  GLRendererShPtr renderer;
  GLResourceManagerShPtr rsrcMgrPtr;
  RootPerGpuDataShPtr gpuDataPtr;
  size_t endDevice = startGpu + numGpus;
  size_t startDevice = startGpu;

  std::unordered_map<std::string, bool> extensionsToUse = {{"GL_NV_vertex_attrib_integer_64bit", false}};

  ScopeGuard unset_renderer = [] {
    ::Rendering::GL::GLRenderer* renderer = ::Rendering::GL::GLRenderer::getCurrentThreadRenderer();
    if (renderer) {
      renderer->makeInactive();
    }
  };

  // first build out the rendering contexts on each GPU and build up the supported extensions
  for (size_t i = startDevice; i < endDevice; ++i) {
    windowSettings.setStrSetting(StrSetting::NAME, windowName + std::to_string(i));
    windowSettings.setIntSetting(IntSetting::GPU_ID, i);

    auto itr = _gpuCache->perGpuData->emplace(new RootPerGpuData(i));

    gpuDataPtr = *itr.first;
    gpuDataPtr->windowPtr = windowMgr.createWindow(windowSettings);
    gpuDataPtr->rendererPtr = windowMgr.createRendererForWindow(rendererSettings, gpuDataPtr->windowPtr);

    renderer = std::dynamic_pointer_cast<GLRenderer>(gpuDataPtr->rendererPtr);
    CHECK(renderer != nullptr);

    gpuDataPtr->makeActiveOnCurrentThread();

#if defined(HAVE_CUDA) && defined(MAPDGL)
    cuGLGetDevices(&cudaDeviceCount, &cudaDevices[0], 32, CU_GL_DEVICE_LIST_ALL);
    CHECK(cudaDeviceCount == 1) << "Expected 1 compatible cuda device for gl context " << i << " but got "
                                << cudaDeviceCount;
    RUNTIME_EX_ASSERT(cudaDevices[0] == _cudaMgr->deviceProperties[i - startDevice].device,
                      "There's a synchronization issue between CUDA/OpenGL devices");
#endif

    // now check extensions
    if (i == startDevice) {
      for (auto& item : extensionsToUse) {
        if (renderer->supportsExtension(item.first)) {
          _gpuCache->supportedExtensions.insert(item.first);
          item.second = true;
        } else {
          item.second = false;
        }
      }
    } else {
      for (auto& item : extensionsToUse) {
        if (item.second && !renderer->supportsExtension(item.first)) {
          _gpuCache->supportedExtensions.erase(item.first);
          item.second = false;
        }
      }
    }

    // make sure to clear the renderer from the current thread
    gpuDataPtr->makeInactive();
  }

  bool supportsInt64 = _gpuCache->supportsInt64();

  // now build the global gpu resources. This is done after all contexts have been built
  // so we know what extensions are supported on all.
  for (size_t i = startDevice; i < endDevice; ++i) {
    if (_cudaMgr) {
      // need to set a cuda context before creating gl/cuda interop buffers
      _cudaMgr->setContext(i - startDevice);
    }

    auto itr = _gpuCache->perGpuData->find(i);
    CHECK(itr != _gpuCache->perGpuData->end());
    gpuDataPtr = *itr;

    renderer = std::dynamic_pointer_cast<GLRenderer>(gpuDataPtr->rendererPtr);
    CHECK(renderer != nullptr);

    gpuDataPtr->makeActiveOnCurrentThread();

    if (i == startDevice && numGpus > 1) {
      _gpuCache->compositorPtr.reset(
          new QueryRenderCompositor(this,
                                    gpuDataPtr->rendererPtr,
                                    defaultWidth,
                                    defaultHeight,
                                    numSamples,
                                    true,
                                    // TODO(croot): do depth testing/stenciling in the compositor.
                                    false,
                                    false,
                                    supportsInt64));
    }

    gpuDataPtr->queryResultBufferPtr.reset(new QueryResultVertexBuffer(renderer.get(), renderMemBytes));

    // create a framebuffer for anti-aliasing.
    // If multi-sampling is enabled, this is used to blit the multi-sampled framebuffers into
    // Otherwise it's used to store the output of an anti-aliasing post-processing pass

    // NOTE: the anti-aliasing framebuffer and smaa pass need to be built before the
    // compositor. This is because the aaFramebuffer and the smaa pass is used
    // by the EGL compositor when multi-sampling is enabled. This is because
    // the EGL compositor uses these resources to blit/sample multi-sampled textures
    // because the EGL compositor does not support multi-sampled textures
    gpuDataPtr->aaFramebufferPtr.reset(
        new QueryFramebuffer(renderer.get(), defaultWidth, defaultHeight, true, false, false, 1));

    gpuDataPtr->smaaPassPtr.reset(new QueryRenderSMAAPass(renderer,
                                                          defaultWidth,
                                                          defaultHeight,
                                                          numSamples,
                                                          QueryRenderSMAAPass::SMAA_QUALITY_PRESET::HIGH,
                                                          QueryRenderSMAAPass::SMAA_EDGE_DETECTION_TYPE::LUMA));

    if (_gpuCache->compositorPtr) {
      const bool overrideCompositorDepth = true;
      const bool overrideCompositorStencil = true;
      gpuDataPtr->msFramebufferPtr.reset(new QueryFramebuffer(
          _gpuCache->compositorPtr.get(), renderer.get(), true, &overrideCompositorDepth, &overrideCompositorStencil));
    } else {
      gpuDataPtr->msFramebufferPtr.reset(
          new QueryFramebuffer(renderer.get(), defaultWidth, defaultHeight, true, true, true, numSamples));
    }

    gpuDataPtr->pboPoolUIntPtr.reset(new QueryIdMapPboPool<unsigned int>(renderer));
    gpuDataPtr->pboPoolIntPtr.reset(new QueryIdMapPboPool<int>(renderer));

    gpuDataPtr->vboBufferPoolPtr.reset(new QueryBufferPool<QueryResultVertexBuffer>(renderer));
    gpuDataPtr->iboBufferPoolPtr.reset(new QueryBufferPool<QueryResultIndexBuffer>(renderer));
    gpuDataPtr->ssboBufferPoolPtr.reset(new QueryBufferPool<QueryResultShaderStorageBuffer>(renderer));
    gpuDataPtr->indiboBufferPoolPtr.reset(new QueryBufferPool<QueryResultIndirectIbo>(renderer));
    gpuDataPtr->indvboBufferPoolPtr.reset(new QueryBufferPool<QueryResultIndirectVbo>(renderer));

    // make sure to clear the renderer from the current thread
    gpuDataPtr->makeInactive();
  }

  // now initialize the query caches now that everything's been initialized
  _gpuCache->polyCacheMap.reset(new SqlPolyQueryCacheMap(_gpuCache.get(), renderPolyCacheBytes));

  LOG(INFO) << "QueryRenderManager initialized for rendering...";
  LOG(INFO) << "  Start GPU          " << startDevice;
  LOG(INFO) << "  Num GPUs           " << numGpus;
  LOG(INFO) << "  Render Cache Limit " << _renderCacheLimit;
  LOG(INFO) << "  Render Mem (bytes) " << renderMemBytes;
  LOG(INFO) << "  Poly Cache (bytes) " << renderPolyCacheBytes;
}

void QueryRenderManager::_resetQueryResultBuffers() noexcept {
  _gpuCache->polyCacheMap->clearOverflowBuffers();
}

void QueryRenderManager::_setCudaContext(const size_t gpuIdx) const {
#ifdef HAVE_CUDA
  _cudaMgr->setContext(gpuIdx);
#endif  // HAVE_CUDA
}

void QueryRenderManager::_setActiveUserWidgetInternal(const std::string& userId, int widgetId) const {
  // purge any idle users
  if (_activeItr == _rendererMap.end() || (userId != _activeItr->userId || widgetId != _activeItr->widgetId)) {
    auto itr = _rendererMap.find(std::make_tuple(userId, widgetId));

    RUNTIME_EX_ASSERT(itr != _rendererMap.end(),
                      "User id: " + userId + ", Widget Id: " + std::to_string(widgetId) + " does not exist.");

    _activeItr = itr;
    LOG(INFO) << "Active render session [userId: " << _activeItr->userId << ", widgetId: " << _activeItr->widgetId
              << "]";
  }

  _updateActiveLastRenderTime();
  _purgeUnusedWidgetsInternal();
}

bool QueryRenderManager::_hasUserInternal(const std::string& userId) const {
  auto& userIdMap = _rendererMap.get<UserId>();

  return (userIdMap.find(userId) != userIdMap.end());
}

bool QueryRenderManager::_hasUserWidgetInternal(const std::string& userId, int widgetId) const {
  return (_rendererMap.find(std::make_tuple(userId, widgetId)) != _rendererMap.end());
}

void QueryRenderManager::_addUserWidgetInternal(const std::string& userId,
                                                int widgetId,
                                                bool doHitTest,
                                                bool doDepthTest) {
  RUNTIME_EX_ASSERT(_rendererMap.find(std::make_tuple(userId, widgetId)) == _rendererMap.end(),
                    "Cannot add user widget. User id: " + userId + " with widget id: " + std::to_string(widgetId) +
                        " already exists.");

  // Check if the current num of connections is maxed out, NOTE: can only add 1 at a time
  // here
  if (_rendererMap.size() == _renderCacheLimit) {
    auto& lastRenderTimeList = _rendererMap.get<LastRenderTime>();
    auto itr = lastRenderTimeList.begin();

    if (_activeItr != _rendererMap.end()) {
      auto activeItr = _rendererMap.project<LastRenderTime>(_activeItr);

      if (itr == activeItr) {
        // We won't remove the active itr if it is the most idle one
        // unless the renderCacheLimit == 1, in which case the
        // active itr is forcibly removed.
        // TODO(croot): Should we always remove the active itr?
        if (_renderCacheLimit == 1) {
          _clearActiveUserWidget();
        } else {
          itr++;
        }
      }
    }

    LOG(INFO) << "QueryRenderManager render cache limit reached. Removing longest-idle connection (" << itr->userId
              << ", " << itr->widgetId << ")";
    lastRenderTimeList.erase(itr);
  }

  _rendererMap.emplace(
      userId, widgetId, new QueryRenderer(_cudaMgr, userId, widgetId, _gpuCache, doHitTest, doDepthTest));
}

void QueryRenderManager::_removeUserWidgetInternal(const std::string& userId, int widgetId) {
  auto itr = _rendererMap.find(std::make_tuple(userId, widgetId));

  RUNTIME_EX_ASSERT(
      itr != _rendererMap.end(),
      "User id: " + userId + "Widget id: " + std::to_string(widgetId) + " does not exist. Cannot remove their caches.");

  _rendererMap.erase(itr);

  if (itr == _activeItr) {
    _clearActiveUserWidget();
  }
}

void QueryRenderManager::_removeUserInternal(const std::string& userId) {
  auto& userIdMap = _rendererMap.get<UserId>();

  auto startEndItr = userIdMap.equal_range(userId);
  RUNTIME_EX_ASSERT(startEndItr.first != userIdMap.end(),
                    "User id " + userId + " does not exist. Cannot remove its caches.");

  if (userId == _activeItr->userId) {
    _clearActiveUserWidget();
  }

  userIdMap.erase(startEndItr.first, startEndItr.second);
}

GpuId QueryRenderManager::getStartGpuId() const {
  return _gpuCache->getStartGpuId();
}

void QueryRenderManager::setActiveUserWidget(const std::string& userId, int widgetId) {
  // DEPRECATED

  // purge any idle users
  std::lock_guard<std::mutex> render_lock(_renderMtx);
  _rndrCmdQueue->runCommand([&] { _setActiveUserWidgetInternal(userId, widgetId); });
}

void QueryRenderManager::setActiveUserWidget(const UserWidgetPair& userWidgetPair) {
  // DEPRECATED
  setActiveUserWidget(std::get<0>(userWidgetPair), std::get<1>(userWidgetPair));
}

bool QueryRenderManager::hasUser(const std::string& userId) const {
  std::lock_guard<std::mutex> render_lock(_renderMtx);
  return _hasUserInternal(userId);
}

bool QueryRenderManager::hasUserWidget(const std::string& userId, int widgetId) const {
  std::lock_guard<std::mutex> render_lock(_renderMtx);
  return _hasUserWidgetInternal(userId, widgetId);
}

bool QueryRenderManager::hasUserWidget(const UserWidgetPair& userWidgetPair) const {
  return hasUserWidget(std::get<0>(userWidgetPair), std::get<1>(userWidgetPair));
}

void QueryRenderManager::addUserWidget(const std::string& userId, int widgetId, bool doHitTest, bool doDepthTest) {
  std::lock_guard<std::mutex> render_lock(_renderMtx);
  return _addUserWidgetInternal(userId, widgetId, doHitTest, doDepthTest);
}

void QueryRenderManager::addUserWidget(const UserWidgetPair& userWidgetPair, bool doHitTest, bool doDepthTest) {
  addUserWidget(std::get<0>(userWidgetPair), std::get<1>(userWidgetPair), doHitTest, doDepthTest);
}

void QueryRenderManager::removeUserWidget(const std::string& userId, int widgetId) {
  std::lock_guard<std::mutex> render_lock(_renderMtx);
  _rndrCmdQueue->runCommand([&] { _removeUserWidgetInternal(userId, widgetId); });
}

void QueryRenderManager::removeUserWidget(const UserWidgetPair& userWidgetPair) {
  removeUserWidget(std::get<0>(userWidgetPair), std::get<1>(userWidgetPair));
}

// Removes all widgets/sessions for a particular user id.
void QueryRenderManager::removeUser(const std::string& userId) {
  std::lock_guard<std::mutex> render_lock(_renderMtx);
  _rndrCmdQueue->runCommand([&] { _removeUserInternal(userId); });
}

void QueryRenderManager::_clearActiveUserWidget() {
  _activeItr = _rendererMap.end();
  LOG(INFO) << "Active render session [userId: -1, widgetId: -1] (unset)";
}

void QueryRenderManager::_purgeUnusedWidgetsInternal() const {
  std::chrono::milliseconds cutoffTime = getCurrentTimeMS() - maxWidgetIdleTime;

  // the currently active itr should not be a purgable
  CHECK(_activeItr == _rendererMap.end() || _activeItr->lastRenderTime >= cutoffTime);

  auto& lastRenderTimeList = _rendererMap.get<LastRenderTime>();

  int cnt = 0;
  auto itr = lastRenderTimeList.begin();
  while (itr != lastRenderTimeList.end() && itr->lastRenderTime < cutoffTime) {
    cnt++;
    itr++;
  }

  LOG_IF(INFO, cnt > 0) << "QueryRenderManager - purging " << cnt << " idle connections.";

  lastRenderTimeList.erase(lastRenderTimeList.begin(), itr);
}

void QueryRenderManager::_updateActiveLastRenderTime() const {
  if (_activeItr == _rendererMap.end()) {
    return;
  }

  _rendererMap.modify(_activeItr, ChangeLastRenderTime());

  auto& lastRenderTimeList = _rendererMap.get<LastRenderTime>();
  auto lastRenderTimeItr = _rendererMap.project<LastRenderTime>(_activeItr);

  lastRenderTimeList.relocate(lastRenderTimeList.end(), lastRenderTimeItr);
}

CudaHandle QueryRenderManager::getCudaHandle(size_t gpuIdx) {
#ifdef HAVE_CUDA
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "Cannot get cuda handle for gpu index " + std::to_string(gpuIdx) + ". There are only " +
                        std::to_string(inOrder.size()) + " gpus available.");

  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(_bufferMtx);

  CudaHandle rtn;
  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _setCudaContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    inOrder[gpuIdx]->queryResultBufferPtr->reset();
    rtn = inOrder[gpuIdx]->queryResultBufferPtr->getCudaHandlePreQuery();
  });

  return rtn;
#else
  CHECK(false) << "Cuda is not activated. Cannot get cuda handle.";
  return CudaHandle();
#endif  // HAVE_CUDA
}

void QueryRenderManager::setCudaHandleUsedBytes(size_t gpuIdx,
                                                size_t numUsedBytes,
                                                const QueryDataLayoutShPtr& vertLayoutPtr) {
#ifdef HAVE_CUDA
  // TODO(croot): deprecate the vertLayoutPtr argument
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "Cannot set cuda handle results for gpu index " + std::to_string(gpuIdx) + ". There are only " +
                        std::to_string(inOrder.size()) + " gpus available.");

  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(_bufferMtx);

  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _setCudaContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    inOrder[gpuIdx]->queryResultBufferPtr->updatePostQuery(numUsedBytes);

    if (vertLayoutPtr) {
      inOrder[gpuIdx]->queryResultBufferPtr->setQueryDataLayout(
          _gpuCache->supportedExtensions, vertLayoutPtr, numUsedBytes);
    } else if (!numUsedBytes) {
      inOrder[gpuIdx]->queryResultBufferPtr->deleteAllQueryDataLayouts();
    }
  });
#else
  CHECK(false) << "Cuda is not activated. Cannot set cuda handle bytes.";
#endif  // HAVE_CUDA
}

void QueryRenderManager::resetQueryResultVertexBuffer(const size_t gpuIdx) {
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "Cannot reset query result vertex buffer for gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(_bufferMtx);

  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _setCudaContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    inOrder[gpuIdx]->queryResultBufferPtr->reset();
  });
}

void QueryRenderManager::bufferVboData(int8_t* data,
                                       const size_t numDataBytes,
                                       const size_t vboBufferOffset,
                                       const size_t gpuIdx) {
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "Cannot get cuda handle for gpu index " + std::to_string(gpuIdx) + ". There are only " +
                        std::to_string(inOrder.size()) + " gpus available.");

  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(_bufferMtx);

  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    auto queryResultBufferPtr = inOrder[gpuIdx]->queryResultBufferPtr;
    auto vbo = queryResultBufferPtr->getGLVertexBufferPtr();
    vbo->bufferSubData(reinterpret_cast<void*>(data), numDataBytes, vboBufferOffset, nullptr);
  });
}

void QueryRenderManager::setRenderBufferDataLayout(const size_t gpuIdx,
                                                   const size_t offsetBytes,
                                                   const size_t numUsedBytes,
                                                   const QueryDataLayoutShPtr& vertLayoutPtr) {
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "Cannot set render buffer data layout for gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  _setCudaContext(gpuIdx);

  RUNTIME_EX_ASSERT(vertLayoutPtr, "A valid data layout is required");

  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(_bufferMtx);

#ifdef HAVE_CUDA
  inOrder[gpuIdx]->queryResultBufferPtr->setQueryDataLayout(
      _gpuCache->supportedExtensions, vertLayoutPtr, numUsedBytes, offsetBytes);
#else   // !HAVE_CUDA
  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    inOrder[gpuIdx]->queryResultBufferPtr->updatePostQuery(numUsedBytes);

    inOrder[gpuIdx]->queryResultBufferPtr->setQueryDataLayout(
        _gpuCache->supportedExtensions, vertLayoutPtr, numUsedBytes, offsetBytes);
  });
#endif  // HAVE_CUDA
}

int QueryRenderManager::getUniformBufferAlignmentBytes(const size_t gpuIdx) const {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::getUniformBufferAlignmentBytes(): Invalid gpu index " +
                        std::to_string(gpuIdx) + ". There are only " + std::to_string(inOrder.size()) +
                        " gpus available.");

  int numBytes(-1);
  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&inOrder, &gpuIdx, &numBytes] {
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    numBytes = ::Rendering::GL::Resources::GLShaderBlockLayout::getUniformBufferAlignmentBytes();
  });
  return numBytes;
}

int QueryRenderManager::getShaderStorageBufferAlignmentBytes(const size_t gpuIdx) const {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::getShaderStorageBufferAlignmentBytes(): Invalid gpu index " +
                        std::to_string(gpuIdx) + ". There are only " + std::to_string(inOrder.size()) +
                        " gpus available.");

  int numBytes(-1);
  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&inOrder, &gpuIdx, &numBytes] {
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    numBytes = ::Rendering::GL::Resources::GLShaderBlockLayout::getShaderStorageBufferAlignmentBytes();
  });
  return numBytes;
}

bool QueryRenderManager::hasPolyTableGpuCache(const std::string& polyTableName, const size_t gpuIdx) const {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::hasPolyTableGpuCache(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  return _gpuCache->hasPolyTableGpuCache(polyTableName, inOrder[gpuIdx]->gpuId);
}

bool QueryRenderManager::hasPolyTableGpuCache(const std::string& polyTableName, const std::string& sqlStr) const {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  return _gpuCache->hasPolyTableGpuCache(polyTableName, sqlStr);
}

bool QueryRenderManager::hasPolyTableGpuCache(const std::string& polyTableName,
                                              const std::string& sqlStr,
                                              const size_t gpuIdx) const {
  std::lock_guard<std::mutex> render_lock(_polyMtx);
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::hasPolyTableGpuCache(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");
  return _gpuCache->hasPolyTableGpuCache(polyTableName, sqlStr, inOrder[gpuIdx]->gpuId);
}

int QueryRenderManager::getPolyTableCacheGpuIdx(const std::string& polyTableName) {
  std::lock_guard<std::mutex> render_lock(_polyMtx);
  auto gpuId = _gpuCache->polyCacheMap->getGpuIdForPolyTableCache(polyTableName);
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  return gpuId - inOrder[0]->gpuId;
}

PolyTableByteData QueryRenderManager::getPolyTableCacheByteInfo(const std::string& polyTableName,
                                                                const std::string& queryStr,
                                                                const size_t gpuIdx) const {
  std::lock_guard<std::mutex> render_lock(_polyMtx);
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::getPolyTableCacheByteInfo(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  return _gpuCache->polyCacheMap->getPolyBufferByteData(inOrder[gpuIdx]->gpuId, polyTableName, queryStr);
}

PolyTableDataInfo QueryRenderManager::getPolyTableCacheDataInfo(const std::string& polyTableName,
                                                                const std::string& queryStr,
                                                                const size_t gpuIdx) const {
  std::lock_guard<std::mutex> render_lock(_polyMtx);
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::getPolyTableCacheDataInfo(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  return _gpuCache->polyCacheMap->getPolyBufferData(inOrder[gpuIdx]->gpuId, polyTableName, queryStr);
}

PolyTableLayoutInfo QueryRenderManager::getPolyTableCacheLayoutInfo(const std::string& polyTableName,
                                                                    const std::string& queryStr) const {
  std::lock_guard<std::mutex> render_lock(_polyMtx);
  return _gpuCache->polyCacheMap->getPolyBufferLayoutData(polyTableName, queryStr);
}

void QueryRenderManager::createPolyTableCache(const std::string& polyTableName,
                                              const std::string& queryStr,
                                              const std::shared_ptr<ResultSet>& queryResults,
                                              const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwner,
                                              const size_t gpuIdx,
                                              const PolyTableByteData& initTableData,
                                              const QueryDataLayoutShPtr& vertLayoutPtr) {
  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::createPolyTableCache(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _setCudaContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();

    try {
      _gpuCache->polyCacheMap->updateCache(_gpuCache,
                                           inOrder[gpuIdx]->gpuId,
                                           polyTableName,
                                           queryStr,
                                           queryResults,
                                           rowSetMemOwner,
                                           initTableData,
                                           vertLayoutPtr,
                                           nullptr);
    } catch (const ::Rendering::RenderError& e) {
      _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr);
      throw e;
    }
  });
}

void QueryRenderManager::updatePolyTableCache(const std::string& polyTableName,
                                              const std::string& queryStr,
                                              const std::shared_ptr<ResultSet>& queryResults,
                                              const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwner,
                                              const size_t gpuIdx,
                                              const PolyTableByteData& initTableData,
                                              const QueryDataLayoutShPtr& vertLayoutPtr) {
  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::updatePolyTableCache(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _setCudaContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();

    try {
      _gpuCache->polyCacheMap->updateCache(_gpuCache,
                                           inOrder[gpuIdx]->gpuId,
                                           polyTableName,
                                           queryStr,
                                           queryResults,
                                           rowSetMemOwner,
                                           initTableData,
                                           vertLayoutPtr,
                                           nullptr);
    } catch (const ::Rendering::RenderError& e) {
      _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr);
      throw e;
    }
  });
}

void QueryRenderManager::setPolyTableCacheRowsAndPolysPerRenderGroup(
    const std::string& polyTableName,
    const std::string& queryStr,
    const size_t gpuIdx,
    const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup) {
  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::setPolyTableCacheRowsAndPolysPerRenderGroup(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _setCudaContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();

    try {
      _gpuCache->polyCacheMap->setRowsAndPolysPerRenderGroup(_gpuCache,
                                                             inOrder[gpuIdx]->gpuId,
                                                             polyTableName,
                                                             queryStr,
                                                             rowsAndPolysPerRenderGroup);
    } catch (const ::Rendering::RenderError& e) {
      _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr);
      throw e;
    }
  });
}

void QueryRenderManager::setPolyTableCacheFirstVertPerRow(const std::string& polyTableName,
                                                          const size_t gpuIdx,
                                                          FirstVertPerRow&& firstVertPerRowMoved) {
  std::lock_guard<std::mutex> render_lock(_polyMtx);
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::setFirstVertPerRow(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  _gpuCache->polyCacheMap->setFirstVertPerRow(inOrder[gpuIdx]->gpuId, polyTableName, std::move(firstVertPerRowMoved));
}

const FirstVertPerRow& QueryRenderManager::getPolyTableCacheFirstVertPerRow(const std::string& polyTableName,
                                                                            const size_t gpuIdx) const {
  std::lock_guard<std::mutex> render_lock(_polyMtx);
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::getFirstVertPerRow(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  return _gpuCache->polyCacheMap->getFirstVertPerRow(inOrder[gpuIdx]->gpuId, polyTableName);
}

void QueryRenderManager::deletePolyTableCache(const std::string& polyTableName, const std::string& queryStr) {
  std::lock_guard<std::mutex> render_lock(_polyMtx);
  runInternalExternalRenderCommand(
      *_rndrCmdQueue, *_rndrCmdExecutor, [&] { _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr); });

  // TODO(croot): what do we do about any query renderer data tables that might be
  // referencing removed caches? Right now the buffers will be kept around until
  // all those query renderers are configured with different data table references
}

void QueryRenderManager::deleteAllPolyTableCaches() {
  std::lock_guard<std::mutex> render_lock(_polyMtx);
  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [this] { _gpuCache->polyCacheMap->clear(); });

  // TODO(croot): see TODO in deletePolyTableCache()
}

void QueryRenderManager::releasePolyTableCacheForRendering(const std::string& polyTableName,
                                                           const std::string& queryStr,
                                                           const size_t gpuIdx,
                                                           const QueryDataLayoutShPtr& ssboLayoutPtr) {
  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::releasePolyTableCacheForRendering(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _cudaMgr->setContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    try {
      _gpuCache->polyCacheMap->updateCachePostQuery(inOrder[gpuIdx]->gpuId, polyTableName, queryStr, ssboLayoutPtr);
    } catch (const ::Rendering::RenderError& e) {
      _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr);
      throw e;
    }
  });
}

void QueryRenderManager::bufferPolyTableCacheVertexData(
    const std::string& polyTableName,
    const std::string& queryStr,
    const size_t gpuIdx,
    const std::vector<double>& verts,
    const ssize_t numVertexDataBytes) {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::bufferPolyTableCacheData(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

#ifdef HAVE_CUDA
  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _setCudaContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();

    PolyCudaHandles polyCudaHandles;
    try {
      polyCudaHandles = _gpuCache->polyCacheMap->getCudaHandlesPreQuery(
          _gpuCache, inOrder[gpuIdx]->gpuId, polyTableName, queryStr);
    } catch (const ::Rendering::RenderError& e) {
      _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr);
      throw e;
    }

    if (numVertexDataBytes > 0) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(polyCudaHandles.verts.handle), &verts[0], numVertexDataBytes);
    }
  });
#else   // !HAVE_CUDA
  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    inOrder[gpuIdx]->makeActiveOnCurrentThread();

    PolyBufferPtrs polyBufferPtrs;
    try {
      polyBufferPtrs = _gpuCache->polyCacheMap->getBufferPtrsPreQuery(
          _gpuCache, inOrder[gpuIdx]->gpuId, polyTableName, queryStr);
    } catch (const ::Rendering::RenderError& e) {
      _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr);
      throw e;
    }

    if (numVertexDataBytes) {
      auto vbo = polyBufferPtrs.verts->getGLVertexBufferPtr();
      vbo->bufferData(const_cast<void*>(reinterpret_cast<const void*>(&verts[0])), numVertexDataBytes);
    }
  });
#endif  // HAVE_CUDA
}

void QueryRenderManager::bufferPolyTableCacheDrawData(
    const std::string& polyTableName,
    const std::string& queryStr,
    const size_t gpuIdx,
    const std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& lineDrawData,
    const std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& polyDrawData,
    const std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& boundsDrawData,
    const PolyTableByteData& polyByteData) {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::bufferPolyTableCacheDrawData(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _setCudaContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();

#ifdef HAVE_CUDA
    PolyCudaHandles polyCudaHandles;
    try {
      polyCudaHandles = _gpuCache->polyCacheMap->getCudaHandlesPreQuery(
          _gpuCache, inOrder[gpuIdx]->gpuId, polyTableName, queryStr);
    } catch (const ::Rendering::RenderError& e) {
      _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr);
      throw e;
    }

    if (polyByteData.numLineLoopBytes > 0) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(polyCudaHandles.lineDrawStruct.handle),
                   &lineDrawData[0],
                   polyByteData.numLineLoopBytes);
    }
    if (polyByteData.numPolyBytes > 0) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(polyCudaHandles.polyDrawStruct.handle),
                   &polyDrawData[0],
                   polyByteData.numPolyBytes);
    }
    if (polyByteData.numBoundsBytes > 0) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(polyCudaHandles.boundsDrawStruct.handle),
                   &boundsDrawData[0],
                   polyByteData.numBoundsBytes);
    }
#else   // !HAVE_CUDA
    PolyBufferPtrs polyBufferPtrs;
    try {
      polyBufferPtrs = _gpuCache->polyCacheMap->getBufferPtrsPreQuery(
          _gpuCache, inOrder[gpuIdx]->gpuId, polyTableName, queryStr);
    } catch (const ::Rendering::RenderError& e) {
      _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr);
      throw e;
    }

    if (polyByteData.numLineLoopBytes > 0) {
      auto ivbo_lines = polyBufferPtrs.lineDrawStruct->getGLIndirectVboPtr();
      ivbo_lines->bufferData(reinterpret_cast<const void*>(&lineDrawData[0]), polyByteData.numLineLoopBytes);
    }
    if (polyByteData.numPolyBytes > 0) {
      auto ivbo_polys = polyBufferPtrs.polyDrawStruct->getGLIndirectVboPtr();
      ivbo_polys->bufferData(reinterpret_cast<const void*>(&polyDrawData[0]), polyByteData.numPolyBytes);
    }
    if (polyByteData.numBoundsBytes > 0) {
      auto ivbo_bounds = polyBufferPtrs.boundsDrawStruct->getGLIndirectVboPtr();
      ivbo_bounds->bufferData(reinterpret_cast<const void*>(&boundsDrawData[0]), polyByteData.numBoundsBytes);
    }
#endif  // HAVE_CUDA
  });
}

void QueryRenderManager::bufferPolyTableCachePerRowData(
    const std::string& polyTableName,
    const std::string& queryStr,
    const size_t gpuIdx,
    const std::unique_ptr<char[]>& perRowData,
    const ssize_t numPerRowDataBytes) {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::bufferPerRowData(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _setCudaContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();

#ifdef HAVE_CUDA
    PolyCudaHandles polyCudaHandles;
    try {
      polyCudaHandles = _gpuCache->polyCacheMap->getCudaHandlesPreQuery(
          _gpuCache, inOrder[gpuIdx]->gpuId, polyTableName, queryStr);
    } catch (const ::Rendering::RenderError& e) {
      _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr);
      throw e;
    }

    if (numPerRowDataBytes > 0) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(polyCudaHandles.perRowData.handle),
                   perRowData.get(),
                   numPerRowDataBytes);
    }
#else   // !HAVE_CUDA
    PolyBufferPtrs polyBufferPtrs;
    try {
      polyBufferPtrs = _gpuCache->polyCacheMap->getBufferPtrsPreQuery(
          _gpuCache, inOrder[gpuIdx]->gpuId, polyTableName, queryStr);
    } catch (const ::Rendering::RenderError& e) {
      _gpuCache->polyCacheMap->deleteCache(polyTableName, queryStr);
      throw e;
    }

    if (numPerRowDataBytes > 0) {
      auto ssbo = polyBufferPtrs.perRowData->getGLShaderStorageBufferPtr();
      ssbo->bufferData(reinterpret_cast<void*>(perRowData.get()), numPerRowDataBytes);
    }
#endif  // HAVE_CUDA
  });
}

//
// in-situ polys
//

PolyBufferPtrs QueryRenderManager::createPolyTableInSituBuffers(const std::string& polyTableName,
                                                                const size_t gpuIdx,
                                                                const PolyTableByteData& initTableData) {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::createPolyTableBuffers(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  PolyBufferPtrs rtn;
  // creating GPU resources, so must run on the render thread
  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _cudaMgr->setContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    rtn = createThePolyTableBuffers(polyTableName, initTableData, inOrder[gpuIdx]);
  });
  return rtn;
}

PolyCudaHandles QueryRenderManager::getPolyTableInSituBuffersCudaHandles(const PolyBufferPtrs& buffers,
                                                                         const size_t gpuIdx) {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::createPolyTableBuffers(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  PolyCudaHandles rtn;
#ifdef HAVE_CUDA
  // accessing GPU resources, so must run on the render thread
  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _cudaMgr->setContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    if (buffers.verts) {
      rtn.verts = buffers.verts->getCudaHandlePreQuery();
    }
    if (buffers.perRowData) {
      rtn.perRowData = buffers.perRowData->getCudaHandlePreQuery();
    }
    if (buffers.lineDrawStruct) {
      rtn.lineDrawStruct = buffers.lineDrawStruct->getCudaHandlePreQuery();
    }
    if (buffers.polyDrawStruct) {
      rtn.polyDrawStruct = buffers.polyDrawStruct->getCudaHandlePreQuery();
    }
    if (buffers.boundsDrawStruct) {
      rtn.boundsDrawStruct = buffers.boundsDrawStruct->getCudaHandlePreQuery();
    }
  });
#endif
  return rtn;
}

void QueryRenderManager::setPolyTableInSituBuffersRowsAndPolysPerRenderGroup(const std::string& polyTableName,
                                                                             const size_t gpuIdx,
                                                                             const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup) {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::setPolyTableBuffersRowsAndPolysPerRenderGroup(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");
  // just updating CPU data, does not need to run on render thread (but still under the render mutex)
  setThePolyTableRowsAndPolysPerRenderGroup(polyTableName, rowsAndPolysPerRenderGroup, inOrder[gpuIdx]);
}

void QueryRenderManager::releasePolyTableInSituBuffersForRendering(const PolyBufferPtrs& buffers,
                                                                   const size_t gpuIdx,
                                                                   const QueryDataLayoutShPtr& vertLayoutPtr,
                                                                   const QueryDataLayoutShPtr& ssboLayoutPtr) {
  std::lock_guard<std::mutex> render_lock(_polyMtx);

  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "QueryRenderManager::releasePolyTableBuffersForRendering(): Invalid gpu index " + std::to_string(gpuIdx) +
                        ". There are only " + std::to_string(inOrder.size()) + " gpus available.");

  // accessing GPU resources, so must run on the render thread
  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _cudaMgr->setContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();
    setThePolyTableBuffersReadyForRender(buffers, vertLayoutPtr, ssboLayoutPtr, _gpuCache->supportedExtensions);
  });
}

//
// lines
//

void QueryRenderManager::bufferLineData(
    const std::string& vega_data_table_name,
    const std::vector<::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData>& lineDrawBufferDataVec,
    const ::QueryRenderer::QueryDataLayout::LayoutType& vertex_layout,
    const std::unique_ptr<char[]>& renderQueryResultData,
    const size_t numRenderDataBytes,
    const ::QueryRenderer::LineTableByteData& lineByteData,
    const std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& indvboData,
    const std::vector<::Rendering::GL::Resources::IndirectDrawIndexData>& indiboData,
    const QueryDataLayoutShPtr& ssboLayoutPtr,
    const QueryDataLayoutShPtr& vertLayoutPtr,
    const bool use_index_buffer,
    const size_t bytesPerColumnType,
    const size_t gpuIdx) {
  RootPerGpuDataMap_in_order& inOrder = _gpuCache->perGpuData->get<inorder>();
  RUNTIME_EX_ASSERT(gpuIdx < inOrder.size(),
                    "Cannot buffer line data for gpu index " + std::to_string(gpuIdx) + ". There are only " +
                        std::to_string(inOrder.size()) + " gpus available.");

  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(_bufferMtx);

  runInternalExternalRenderCommand(*_rndrCmdQueue, *_rndrCmdExecutor, [&] {
    _setCudaContext(gpuIdx);
    inOrder[gpuIdx]->makeActiveOnCurrentThread();

    auto lineDataBufferPtrs = createTheLineTableBuffers(vega_data_table_name, lineByteData, inOrder[gpuIdx]);

#ifdef HAVE_CUDA
    if (lineDataBufferPtrs.verts) {
      auto vertsCudaHandle = lineDataBufferPtrs.verts->getCudaHandlePreQuery();
      size_t cuVertexByteOffset = 0;
      for (const auto& lineDrawBufferData : lineDrawBufferDataVec) {
        cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(vertsCudaHandle.handle) + cuVertexByteOffset,
                     &(*lineDrawBufferData.primary_vertices_ptr)[0],
                     lineDrawBufferData.primary_vertices_ptr->size() * bytesPerColumnType);
        cuVertexByteOffset += lineDrawBufferData.primary_vertices_ptr->size() * bytesPerColumnType;
      }
      if (vertex_layout == ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL) {
        for (const auto& lineDrawBufferData : lineDrawBufferDataVec) {
          cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(vertsCudaHandle.handle) + cuVertexByteOffset,
                       &(*lineDrawBufferData.secondary_vertices_ptr)[0],
                       lineDrawBufferData.secondary_vertices_ptr->size() * bytesPerColumnType);
          cuVertexByteOffset += lineDrawBufferData.secondary_vertices_ptr->size() * bytesPerColumnType;
        }
      }
    }

    if (use_index_buffer && lineByteData.numIndexBytes > 0) {
      CHECK(lineDataBufferPtrs.indices);
      auto indicesCudaHandle = lineDataBufferPtrs.indices->getCudaHandlePreQuery();

      size_t cuIndexByteOffset = 0;
      for (const auto& lineDrawBufferData : lineDrawBufferDataVec) {
        cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(indicesCudaHandle.handle),
                     &(*lineDrawBufferData.indices_ptr)[0] + cuIndexByteOffset,
                     lineDrawBufferData.indices_ptr->size() * sizeof(unsigned int));
        cuIndexByteOffset += lineDrawBufferData.indices_ptr->size() * sizeof(unsigned int);
      }
    }

    if (lineDataBufferPtrs.perRowData) {
      auto perRowDataCudaHandle = lineDataBufferPtrs.perRowData->getCudaHandlePreQuery();
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(perRowDataCudaHandle.handle),
                   renderQueryResultData.get(),
                   lineByteData.numRowDataBytes);
    }

    if (lineDataBufferPtrs.indirectVertexStruct) {
      auto indirectVertexStructCudaHandle = lineDataBufferPtrs.indirectVertexStruct->getCudaHandlePreQuery();
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(indirectVertexStructCudaHandle.handle),
                   &indvboData[0],
                   lineByteData.numIndirectVertexBytes);
    }

    if (use_index_buffer && lineDataBufferPtrs.indirectIndexStruct) {
      auto indirectIndexStructCudaHandle = lineDataBufferPtrs.indirectIndexStruct->getCudaHandlePreQuery();
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(indirectIndexStructCudaHandle.handle),
                   &indiboData[0],
                   lineByteData.numIndirectIndexBytes);
    }
#else   // !HAVE_CUDA
    if (lineDataBufferPtrs.verts) {
      auto vbo = lineDataBufferPtrs.verts->getGLVertexBufferPtr();
      size_t vboByteOffset = 0;
      for (const auto& lineDrawBufferData : lineDrawBufferDataVec) {
        vbo->bufferSubData(reinterpret_cast<void*>(&(*lineDrawBufferData.primary_vertices_ptr)[0]),
                          lineDrawBufferData.primary_vertices_ptr->size() * bytesPerColumnType,
                          vboByteOffset,
                          nullptr);
        vboByteOffset += lineDrawBufferData.primary_vertices_ptr->size() * bytesPerColumnType;
      }
      if (vertex_layout == ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL) {
        for (const auto& lineDrawBufferData : lineDrawBufferDataVec) {
          vbo->bufferSubData(reinterpret_cast<void*>(&(*lineDrawBufferData.secondary_vertices_ptr)[0]),
                            lineDrawBufferData.secondary_vertices_ptr->size() * bytesPerColumnType,
                            vboByteOffset,
                            nullptr);
          vboByteOffset += lineDrawBufferData.secondary_vertices_ptr->size() * bytesPerColumnType;
        }
      }
    }

    if (lineByteData.numIndexBytes > 0) {
      CHECK(lineDataBufferPtrs.indices);
      size_t indexBufSz = 0;
      for (const auto& lineDrawBufferData : lineDrawBufferDataVec) {
        indexBufSz += lineDrawBufferData.indices_ptr->size();
      }

      std::vector<unsigned int> indexBufVec;
      indexBufVec.reserve(indexBufSz);
      for (const auto& lineDrawBufferData : lineDrawBufferDataVec) {
        indexBufVec.insert(
            indexBufVec.end(), lineDrawBufferData.indices_ptr->begin(), lineDrawBufferData.indices_ptr->end());
      }
      auto ibo = lineDataBufferPtrs.indices->getGLIndexBufferPtr();
      ibo->bufferData(indexBufVec);
    }

    if (lineDataBufferPtrs.perRowData) {
      auto ssbo = lineDataBufferPtrs.perRowData->getGLShaderStorageBufferPtr();
      ssbo->bufferData(reinterpret_cast<void*>(renderQueryResultData.get()), numRenderDataBytes, nullptr);
    }

    if (lineDataBufferPtrs.indirectVertexStruct) {
      auto indvbo = lineDataBufferPtrs.indirectVertexStruct->getGLIndirectVboPtr();
      indvbo->bufferData(indvboData);
    }

    if (use_index_buffer && lineDataBufferPtrs.indirectIndexStruct) {
      auto indibo = lineDataBufferPtrs.indirectIndexStruct->getGLIndirectIboPtr();
      indibo->bufferData(indiboData);
    }
#endif  // HAVE_CUDA
    setTheLineTableBuffersReadyForRender(lineDataBufferPtrs, ssboLayoutPtr, vertLayoutPtr, _gpuCache->supportedExtensions);

  });
}

void QueryRenderManager::_configureRenderInternal(const std::shared_ptr<rapidjson::Document>& jsonDocumentPtr) {
  _activeItr->renderer->setJSONDocument(jsonDocumentPtr, false);
}

void QueryRenderManager::_configureRenderInternal(const std::string& jsonDocumentStr) {
  _activeItr->renderer->setJSONConfig(jsonDocumentStr, false);
}

void QueryRenderManager::configureRender(const std::shared_ptr<rapidjson::Document>& jsonDocumentPtr,
                                         Executor* executor) {
  // DEPRECATED
  std::lock_guard<std::mutex> render_lock(_renderMtx);

  RUNTIME_EX_ASSERT(_activeItr != _rendererMap.end(),
                    "ConfigureRender: There is no active user/widget id. Must set a user/widget id active before "
                    "configuring the render.");

  _rndrCmdQueue->runCommand([&] {
    // need to update the data layout of the query result buffer before building up
    // from the json obj
    if (executor) {
      _activeItr->renderer->updateResultsPostQuery(executor);
    }
    _configureRenderInternal(jsonDocumentPtr);
  });
}

size_t QueryRenderManager::getNumGpus() const {
  return _gpuCache->perGpuData->size();
}

std::vector<GpuId> QueryRenderManager::getAllGpuIds() const {
  std::vector<GpuId> rtn;
  for (auto itr : *(_gpuCache->perGpuData)) {
    rtn.push_back(itr->gpuId);
  }

  return rtn;
}

void QueryRenderManager::_renderInternal() {
  _activeItr->renderer->render();
  _updateActiveLastRenderTime();
}

void QueryRenderManager::render() {
  std::lock_guard<std::mutex> render_lock(_renderMtx);

  RUNTIME_EX_ASSERT(_activeItr != _rendererMap.end(),
                    "render(): There is no active user/widget id. Must set a user/widget id active before rendering.");

  _rndrCmdQueue->runCommand([this] { _renderInternal(); }, [this] { _resetQueryResultBuffers(); });
}

PngData QueryRenderManager::_renderToPngInternal(int compressionLevel) {
  PngData rtn = _activeItr->renderer->renderToPng(compressionLevel);

  _updateActiveLastRenderTime();

  return rtn;
}

RawRenderData QueryRenderManager::renderAndGetPixelData() {
  // DEPRECATED
  std::lock_guard<std::mutex> render_lock(_renderMtx);

  RUNTIME_EX_ASSERT(_activeItr != _rendererMap.end(),
                    "There is no active user/widget id. Must set a user/widget id active before rendering.");

  RawRenderData rtn;
  _rndrCmdQueue->runCommand(
      [this, &rtn] {
        rtn = _activeItr->renderer->renderRawData();
        _updateActiveLastRenderTime();
      },
      [this] { _resetQueryResultBuffers(); });

  return rtn;
}

PngData QueryRenderManager::renderToPng(const int compressionLevel) {
  // DEPRECATED
  std::lock_guard<std::mutex> render_lock(_renderMtx);

  RUNTIME_EX_ASSERT(_activeItr != _rendererMap.end(),
                    "There is no active user/widget id. Must set a user/widget id active before rendering.");

  PngData rtn;
  _rndrCmdQueue->runCommand([&] { rtn = _renderToPngInternal(compressionLevel); },
                            [this] { _resetQueryResultBuffers(); });
  return rtn;
}

void QueryRenderManager::_executeVegaParse(const std::string& userId,
                                           const int widgetId,
                                           const std::string& jsonStr,
                                           RenderInfo* renderInfo,
                                           std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr) {
  CHECK(renderTimerPtr);
  auto clock_begin = timer_start();

  _configureRenderInternal(jsonStr);

  CHECK(renderInfo);

  if (renderInfo->render_allocator_map_ptr) {
    // unmap any used buffers from cuda back to opengl
    renderInfo->render_allocator_map_ptr->prepForRendering(nullptr);
  }

  // Apply projections after calling prepForRendering. For now, we will assume all buffers have been unmapped back to
  // GL. The projection code will map the buffers to CUDA and then unset cuda handles for Rendering use once it's done.
  _applyProjectionTransform();

  // Note: this time includes query queue time
  renderTimerPtr->vega_parse_time_ms = timer_stop(clock_begin) - renderTimerPtr->getFullExecutionTime();
}

void QueryRenderManager::_applyProjectionTransform() {
  _activeItr->renderer->applyProjectionTransforms();
}

RenderRequestInfo QueryRenderManager::_executeRender(const std::string& userId,
                                                     const int widgetId,
                                                     const std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr,
                                                     QueryRenderCB queryRenderFunc) {
  CHECK(_activeItr != _rendererMap.end());
  CHECK_EQ(_activeItr->userId, userId);
  CHECK_EQ(_activeItr->widgetId, widgetId);
  CHECK(renderTimerPtr);

  // NOTE: we are not capturing a lock here as the PendingRenderClosure should've attained that
  // lock. And the PendingRenderClosure should be making this call.
  // Also note that we are not unsetting any query execution params or
  // resetting query result buffers as that should also be handled in the
  // destructor of the PendingRenderClosuere.

  auto clock_begin = timer_start();

  auto renderdata = queryRenderFunc(_activeItr->renderer);
  _updateActiveLastRenderTime();

  // Note: this time includes query queue time
  renderTimerPtr->render_time_ms = timer_stop(clock_begin);

  return RenderRequestInfo(
      std::move(renderdata), renderTimerPtr->getFullExecutionTime(), renderTimerPtr->getFullRenderTime());
}

void QueryRenderManager::_cleanupDistributedRender(const std::string& userId, const int widgetId) {
  CHECK(_activeItr != _rendererMap.end());
  CHECK_EQ(_activeItr->userId, userId);
  CHECK_EQ(_activeItr->widgetId, widgetId);
  _rndrCmdQueue->runCommand([&] {
    _activeItr->renderer->unsetQueryExecutionParams();
    _resetQueryResultBuffers();
  });
}

void QueryRenderManager::_setDistributedExecutionParamsInternal(
    const std::string& userId,
    const int widgetId,
    Executor* executor,
    QueryParseCB queryParseFunc,
    QueryExecCB queryExecFunc,
    std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr,
    const int16_t nodeIdx,
    const bool doHitTest,
    const bool doDepthTest) {
  _rndrCmdQueue->runCommand([&] {
    if (!_hasUserWidgetInternal(userId, widgetId)) {
      _addUserWidgetInternal(userId, widgetId, doHitTest, doDepthTest);
    }
    _setActiveUserWidgetInternal(userId, widgetId);
    _activeItr->renderer->setQueryExecutionParams(executor, queryParseFunc, queryExecFunc, renderTimerPtr, nodeIdx);
  });
}

void QueryRenderManager::_executeDistributedParseInternal(const std::string& userId,
                                                          const int widgetId,
                                                          const std::string& jsonStr,
                                                          RenderInfo* renderInfo,
                                                          std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr) {
  // NOTE: we are not capturing a lock here as the PendingRenderClosure should've attained that
  // lock. And the PendingRenderClosure should be making this call.
  // Also note that we are not unsetting any query execution params or
  // resetting query result buffers as that should also be handled in the
  // destructor of the PendingRenderClosuere.
  CHECK(_activeItr != _rendererMap.end());
  CHECK_EQ(_activeItr->userId, userId);
  CHECK_EQ(_activeItr->widgetId, widgetId);
  _rndrCmdQueue->runCommand([&] { _executeVegaParse(userId, widgetId, jsonStr, renderInfo, renderTimerPtr); });
}

AggDataMap QueryRenderManager::_getDistributedMergeData(const std::string& userId, const int widgetId) const {
  // SEE NOTE in _executeDistributedParseInternal about locking
  CHECK(_activeItr != _rendererMap.end());
  CHECK_EQ(_activeItr->userId, userId);
  CHECK_EQ(_activeItr->widgetId, widgetId);
  return _activeItr->renderer->getAggDataMapAndClearOpp();
}

void QueryRenderManager::_setDistributedMergeData(const std::string& userId,
                                                  const int widgetId,
                                                  const AggDataMap& mergedData) {
  // SEE NOTE in _executeDistributedParseInternal about locking
  CHECK(_activeItr != _rendererMap.end());
  CHECK_EQ(_activeItr->userId, userId);
  CHECK_EQ(_activeItr->widgetId, widgetId);
  _rndrCmdQueue->runCommand([&] { _activeItr->renderer->setAggDataMap(mergedData); });
}

RenderRequestInfo QueryRenderManager::_executeDistributedRenderInternal(
    const std::string& userId,
    const int widgetId,
    const std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr) {
  // SEE NOTE in _executeDistributedParseInternal about locking
  CHECK(_activeItr != _rendererMap.end());
  CHECK_EQ(_activeItr->userId, userId);
  CHECK_EQ(_activeItr->widgetId, widgetId);
  RenderRequestInfo rtn;
  _rndrCmdQueue->runCommand([&] {
    rtn = _executeRender(userId, widgetId, renderTimerPtr, [](const QueryRendererUqPtr& activeRenderer) {
      return activeRenderer->renderRawData();
    });
  });
  return rtn;
}

RenderRequestInfo QueryRenderManager::_executeCustomDistributedRenderInternal(
    const std::string& userId,
    const int widgetId,
    QueryRenderCB queryRenderFunc,
    const std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr) {
  // SEE NOTE in _executeDistributedParseInternal about locking
  CHECK(_activeItr != _rendererMap.end());
  CHECK_EQ(_activeItr->userId, userId);
  CHECK_EQ(_activeItr->widgetId, widgetId);
  RenderRequestInfo rtn;
  _rndrCmdQueue->runCommand([&] { rtn = _executeRender(userId, widgetId, renderTimerPtr, queryRenderFunc); });
  return rtn;
}

PngData QueryRenderManager::_executeDistributedCompositeRenderInternal(const std::string& userId,
                                                                       const int widgetId,
                                                                       const std::string& jsonStr,
                                                                       const std::vector<RawRenderData>& buffers,
                                                                       const int compressionLevel) {
  // SEE NOTE in _executeDistributedParseInternal about locking
  PngData rtn;
  CHECK(_activeItr != _rendererMap.end());
  CHECK_EQ(_activeItr->userId, userId);
  CHECK_EQ(_activeItr->widgetId, widgetId);
  _rndrCmdQueue->runCommand([&] { rtn = _activeItr->renderer->compositeRenderDataToPng(buffers, compressionLevel); });
  return rtn;
}

std::string QueryRenderManager::_getDistributedVegaMetaData(const std::string& userId, const int widgetId) const {
  CHECK(_activeItr != _rendererMap.end());
  CHECK_EQ(_activeItr->userId, userId);
  CHECK_EQ(_activeItr->widgetId, widgetId);
  return _activeItr->renderer->getVegaMetaData();
}

RenderRequestInfo QueryRenderManager::runCustomRenderRequest(const std::string& userId,
                                                             const int widgetId,
                                                             const std::string& jsonStr,
                                                             Executor* executor,
                                                             RenderInfo* renderInfo,
                                                             QueryParseCB queryParseFunc,
                                                             QueryExecCB queryExecFunc,
                                                             QueryRenderCB queryRenderFunc,
                                                             const bool doHitTest,
                                                             const bool doDepthTest,
                                                             const int16_t nodeIdx) {
  auto renderTimerPtr = std::make_shared<RenderQueryExecuteTimer>();
  std::lock_guard<std::mutex> render_lock(_renderMtx);

  RenderRequestInfo rtn;
  _rndrCmdQueue->runCommand(
      [&] {
        if (!_hasUserWidgetInternal(userId, widgetId)) {
          _addUserWidgetInternal(userId, widgetId, doHitTest, doDepthTest);
        }
        _setActiveUserWidgetInternal(userId, widgetId);

        _activeItr->renderer->setQueryExecutionParams(executor, queryParseFunc, queryExecFunc, renderTimerPtr, nodeIdx);
        _executeVegaParse(userId, widgetId, jsonStr, renderInfo, renderTimerPtr);
        rtn = _executeRender(userId, widgetId, renderTimerPtr, queryRenderFunc);
      },
      [this] {
        if (_activeItr != _rendererMap.end()) {
          _activeItr->renderer->unsetQueryExecutionParams();
        }
        _resetQueryResultBuffers();
      });
  return rtn;
}

RenderRequestInfo QueryRenderManager::runCustomRenderRequest(const UserWidgetPair& userWidgetPair,
                                                             const std::string& jsonStr,
                                                             Executor* executor,
                                                             RenderInfo* renderInfo,
                                                             QueryParseCB queryParseFunc,
                                                             QueryExecCB queryExecFunc,
                                                             QueryRenderCB queryRenderFunc,
                                                             const bool doHitTest,
                                                             const bool doDepthTest,
                                                             const int16_t nodeIdx) {
  return runCustomRenderRequest(userWidgetPair.first,
                                userWidgetPair.second,
                                jsonStr,
                                executor,
                                renderInfo,
                                queryParseFunc,
                                queryExecFunc,
                                queryRenderFunc,
                                doHitTest,
                                doDepthTest,
                                nodeIdx);
}

RenderRequestInfo QueryRenderManager::runPixelDataRenderRequest(const UserWidgetPair& userWidgetPair,
                                                                const int16_t node_idx,
                                                                const std::string& jsonStr,
                                                                Executor* executor,
                                                                RenderInfo* renderInfo,
                                                                QueryParseCB queryParseFunc,
                                                                QueryExecCB queryExecFunc,
                                                                const bool doHitTest,
                                                                const bool doDepthTest) {
  return runPixelDataRenderRequest(userWidgetPair.first,
                                   userWidgetPair.second,
                                   node_idx,
                                   jsonStr,
                                   executor,
                                   renderInfo,
                                   queryParseFunc,
                                   queryExecFunc,
                                   doHitTest,
                                   doDepthTest);
}

RenderRequestInfo QueryRenderManager::runPixelDataRenderRequest(const std::string& userId,
                                                                const int widgetId,
                                                                const int16_t nodeIdx,
                                                                const std::string& jsonStr,
                                                                Executor* executor,
                                                                RenderInfo* renderInfo,
                                                                QueryParseCB queryParseFunc,
                                                                QueryExecCB queryExecFunc,
                                                                const bool doHitTest,
                                                                const bool doDepthTest) {
  return runCustomRenderRequest(
      userId,
      widgetId,
      jsonStr,
      executor,
      renderInfo,
      queryParseFunc,
      queryExecFunc,
      [](const QueryRendererUqPtr& activeRenderer) { return activeRenderer->renderRawData(); },
      doHitTest,
      doDepthTest,
      nodeIdx);
}

RenderRequestInfo QueryRenderManager::runRenderRequest(const std::string& userId,
                                                       const int widgetId,
                                                       const std::string& jsonStr,
                                                       Executor* executor,
                                                       RenderInfo* renderInfo,
                                                       QueryParseCB queryParseFunc,
                                                       QueryExecCB queryExecFunc,
                                                       const int compressionLevel,
                                                       const bool doHitTest,
                                                       const bool doDepthTest) {
  return runCustomRenderRequest(userId,
                                widgetId,
                                jsonStr,
                                executor,
                                renderInfo,
                                queryParseFunc,
                                queryExecFunc,
                                [this, &compressionLevel](const QueryRendererUqPtr& activeRenderer) {
                                  auto pngdata = activeRenderer->renderToPng(compressionLevel);
                                  return std::string(std::string(pngdata.pngDataPtr.get(), pngdata.pngSize));
                                },
                                doHitTest,
                                doDepthTest);
}

PngData QueryRenderManager::compositeRenderDataToPng(const UserWidgetPair& userWidgetPair,
                                                     const std::string& jsonStr,
                                                     const std::vector<RawRenderData>& buffers,
                                                     const int compressionLevel) {
  return compositeRenderDataToPng(userWidgetPair.first, userWidgetPair.second, jsonStr, buffers, compressionLevel);
}

PngData QueryRenderManager::compositeRenderDataToPng(const std::string& userId,
                                                     const int widgetId,
                                                     const std::string& jsonStr,
                                                     const std::vector<RawRenderData>& buffers,
                                                     const int compressionLevel) {
  std::lock_guard<std::mutex> render_lock(_renderMtx);
  PngData rtn;
  _rndrCmdQueue->runCommand(
      [&] {
        if (!_hasUserWidgetInternal(userId, widgetId)) {
          bool doHitTest = false;
          bool doDepthTest = false;
          for (auto& renderData : buffers) {
            for (auto& itr : renderData.passData) {
              if (itr.second.rowIdsA.size()) {
                doHitTest = true;
                break;
              }
            }
            if (doHitTest) {
              break;
            }
          }
          _addUserWidgetInternal(userId, widgetId, doHitTest, doDepthTest);
        }
        _setActiveUserWidgetInternal(userId, widgetId);

        // NOTE: not setting the query execution parameters here.
        // This should allow the data structures to be built from
        // the vega json, but no query will be executed as that
        // has been done already by the time we reach here
        //
        // We still need to configure the renderer with the vega
        // for hit-testing and accumulation rendering
        _configureRenderInternal(jsonStr);

        rtn = _activeItr->renderer->compositeRenderDataToPng(buffers, compressionLevel);
      },
      [this] { _resetQueryResultBuffers(); });
  return rtn;
}

std::string QueryRenderManager::getVegaMetaData(const std::string& userId, const int widgetId) const {
  std::lock_guard<std::mutex> render_lock(_renderMtx);
  if (_activeItr == _rendererMap.end() || _activeItr->userId != userId || _activeItr->widgetId != widgetId) {
    RUNTIME_EX_ASSERT(_hasUserWidgetInternal(userId, widgetId),
                      "The user/widget id pair: " + userId + ":" + std::to_string(widgetId) + " does not exist.");
    _rndrCmdQueue->runCommand([&] { _setActiveUserWidgetInternal(userId, widgetId); });
  }

  return _activeItr->renderer->getVegaMetaData();
}

std::tuple<int32_t, int64_t, std::string, int16_t> QueryRenderManager::getIdAt(size_t x, size_t y, size_t pixelRadius) {
  std::lock_guard<std::mutex> render_lock(_renderMtx);

  RUNTIME_EX_ASSERT(_activeItr != _rendererMap.end(),
                    "getIdAt(): There is no active user/widget id. Must set an active user/widget id before "
                    "requesting pixel data.");

  HitInfo hitInfo;
  _rndrCmdQueue->runCommand([&] { hitInfo = _activeItr->renderer->getIdAt(x, y, pixelRadius); });

  // ids go from 0 to numitems-1, but since we're storing
  // the ids as unsigned ints, and there isn't a way to specify the
  // clear value for secondary buffers, we need to account for that
  // offset here
  int32_t rtnTableId = hitInfo.tableId - 1;
  auto rtnRowId = static_cast<int64_t>(hitInfo.rowId) - 1;
  auto idx = static_cast<int8_t>(hitInfo.vegaDataId) - 1;
  auto nodeIdx = hitInfo.nodeIdx - 1;
  std::string vega_table_name = _activeItr->renderer->getVegaTableNameFromIndex(idx);
  _updateActiveLastRenderTime();

  return std::make_tuple(rtnTableId, rtnRowId, vega_table_name, nodeIdx);
}

bool QueryRenderManager::isPolyQueryCache(const TableId tableId) const {
  std::lock_guard<std::mutex> render_lock(_renderMtx);
  RUNTIME_EX_ASSERT(_activeItr != _rendererMap.end(),
                    "getIdAt(): There is no active user/widget id. Must set an active user/widget id before "
                    "requesting table info.");

  return _activeItr->renderer->getVegaTableTypeWithTableId(tableId) == QueryDataTableBaseType::POLY;
}

std::string QueryRenderManager::getQueryForQueryCache(const TableId tableId) const {
  return _gpuCache->renderQueryCacheMap.getQueryForCache(tableId);
}

const DBTableInfo& QueryRenderManager::getPrimaryQueryCacheTableInfoRef(const TableId tableId) const {
  return _gpuCache->renderQueryCacheMap.getQueryCachePrimaryTableInfoRef(tableId);
}

std::pair<const ResultSet*, const std::vector<TargetMetaInfo>*> QueryRenderManager::getQueryCacheResults(
    const TableId tableId) const {
  return _gpuCache->renderQueryCacheMap.getQueryCacheResults(tableId);
}

}  // namespace QueryRenderer
