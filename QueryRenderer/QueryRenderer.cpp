#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Enums.h>

#include "Data/QueryDataTable.h"
#include "Data/Utils.h"
#include "Marks/BaseMark.h"
#include "Marks/Utils.h"
#include "Projections/Projection.h"
#include "Projections/Utils.h"
#include "QueryRenderer.h"
#include "QueryRendererContext.h"
#include "Rendering/DistributedRenderBufferCompositor.h"
#include "Rendering/QueryFramebuffer.h"
#include "Rendering/QueryRenderCompositor.h"
#include "Rendering/QueryRenderSMAAPass.h"
#include "Scales/BaseScale.h"
#include "Scales/ScaleFactory.h"
#include "Shared/measure.h"
#include "Utils/ProfUtils.h"

#include <png.h>
#include <boost/algorithm/string/join.hpp>
#include <cstring>
#include <thread>
#include <vector>
#include "rapidjson/error/en.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::DeviceContext;
using ::GfxDriver::DeviceContextShPtr;
using ::GfxDriver::PixelFormat;
using ::GfxDriver::GL::OpenGLContext;

static const GpuId EMPTY_GPUID = 1000000000;

using Array2df = ::GfxDriver::Objects::Array2d<float>;

static Array2df createGaussianKernel(int kernelSize, float stddev = 1.0) {
  // NOTE: it is reasonable to create the gaussian kernel as a 2D
  // array for getIdAt() since we are only using the gaussian values
  // for sums and not as coefficients. If the latter, like in performing
  // a gaussian blur in image processing, then we'd want to take advantage
  // of the fact that the gaussian kernel is seperable:
  // See:
  // https://en.wikipedia.org/wiki/Gaussian_blur
  // and
  // https://en.wikipedia.org/wiki/Separable_filter
  assert(kernelSize > 0 && kernelSize % 2 == 1);

  Array2df kernel(kernelSize, kernelSize);

  std::unique_ptr<float[]> kernel1d(new float[kernelSize]);
  int i, j;
  float stddevsq2x = 2.0 * stddev * stddev;

  // NOTE: kernel size will always be odd
  int halfKernelSize = kernelSize / 2;
  for (i = -halfKernelSize, j = 0; i <= halfKernelSize; ++i, ++j) {
    kernel1d[j] =
        std::pow(M_E, -float(i * i) / stddevsq2x) / std::sqrt(M_PI * stddevsq2x);
  }

  for (i = 0; i < kernelSize; ++i) {
    for (j = 0; j < kernelSize; ++j) {
      kernel[i][j] = kernel1d[i] * kernel1d[j];
    }
  }

  return kernel;
}

static bool idCounterCompare(const std::pair<unsigned int, float>& a,
                             const std::pair<unsigned int, float>& b) {
  return (a.second < b.second);
}

QueryRenderer::QueryRenderer(CudaMgr_Namespace::CudaMgr* cudaMgr,
                             const RenderSession* render_session,
                             RootCache& qrmGpuCache,
                             GfxDriver::ShaderManager& shaderMgr,
                             const bool doHitTest,
                             const bool doDepthTest) noexcept
    : _ctx(std::make_unique<QueryRendererContext>(cudaMgr,
                                                  render_session,
                                                  qrmGpuCache,
                                                  shaderMgr,
                                                  doHitTest,
                                                  doDepthTest))
    , _pboGpu(EMPTY_GPUID)
    , _idPixelsDirty(false) {}

QueryRenderer::~QueryRenderer() {
  _clearAll();
}

void QueryRenderer::_clearAll(bool preserveDimensions /*=false*/) {
  // Some GPU Resources (e.g. line buffer pools) require QueryRendererContext objects that
  // are cleared in `_ctx->_clear()`. Therefore, we clear our GPU resources first before
  // clearing the QRC related information.

  // clear our gpu resources
  _releasePbo();
  _releaseLineOrPolyBuffers();

  _ctx->_clear(preserveDimensions);
}

void QueryRenderer::_resizeFramebuffers(int width, int height) {
  auto& qrmGpuCache = _ctx->getRootGpuCache();
  auto& qrmPerGpuData = qrmGpuCache.getRootPerGpuData();

  // for EGL compositing to work, the compositor needs to be
  // resized first
  // We're keeping this logic for the other window manager
  // libraries (i.e. GLX) as it will work there too.

  // get the iterator to the compositor gpu first

  auto compositorPtr = qrmGpuCache.getCompositorPtr();
  auto distCompPtr =
      (_ctx->isAggregatorRender()
           ? &qrmGpuCache.getDistributedCompositor(_ctx->getShaderManager())
           : nullptr);
  if (qrmPerGpuData.size() > 1) {
    auto qrmItr = qrmPerGpuData.begin();
    qrmItr = qrmPerGpuData.find(qrmGpuCache.getCompositorGpuId());
    CHECK(qrmItr != qrmPerGpuData.end());

    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&(*qrmItr)->getDeviceContext(),
                                                       false);
    (*qrmItr)->resize(width, height, compositorPtr, distCompPtr);

    // resize the non-compositor gpu framebuffers last
    // but make sure to pass empty compositors to the
    // resize function
    compositorPtr = nullptr;
    distCompPtr = nullptr;
    for (auto& gpuDataItr : qrmPerGpuData) {
      if (gpuDataItr->getGpuId() != (*qrmItr)->getGpuId()) {
        ctx_guard.activate(&gpuDataItr->getDeviceContext());
        gpuDataItr->resize(width, height, compositorPtr, distCompPtr);
      }
    }
  } else {
    for (auto& gpuDataItr : qrmPerGpuData) {
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpuDataItr->getDeviceContext(),
                                                         false);
      gpuDataItr->resize(width, height, compositorPtr, distCompPtr);
    }
  }
}

namespace JSONSchema_v1 {
constexpr char kDataProp[] = "data";
constexpr char kProjProp[] = "projections";
constexpr char kScaleProp[] = "scales";
constexpr char kMarkProp[] = "marks";
constexpr char kWidthProp[] = "width";
constexpr char kHeightProp[] = "height";
}  // namespace JSONSchema_v1

void QueryRenderer::_initFromJSON(const std::string& configJSON, bool forceUpdate) {
  auto jsonDocumentPtr = std::make_unique<rapidjson::Document>();

  jsonDocumentPtr->Parse(configJSON.c_str());

  // TODO(croot): this can be removed if the executor will handle the initial parse.
  RUNTIME_EX_ASSERT(
      !jsonDocumentPtr->HasParseError(),
      RapidJSONUtils::createJsonParseError(
          JSONLocation(_ctx->getRenderSession(), nullptr, rapidjson::Pointer()),
          "json offset: " + std::to_string(jsonDocumentPtr->GetErrorOffset()) +
              ", error: " +
              rapidjson::GetParseError_En(jsonDocumentPtr->GetParseError())));

  JSONLocation root_loc(
      _ctx->getRenderSession(), jsonDocumentPtr.get(), rapidjson::Pointer());

  if (forceUpdate) {
    _ctx->_clear(false);
  }

  //
  // Render dimensions
  //
  if (!_ctx->_jsonCache || *_ctx->_jsonCache != *jsonDocumentPtr ||
      _ctx->jsonNeedsUpdating()) {
    RUNTIME_EX_ASSERT(root_loc.isObject(),
                      RapidJSONUtils::createJsonParseError(
                          root_loc, "Root object is not a JSON object."));

    const auto width_loc = root_loc.getMember(JSONSchema_v1::kWidthProp);
    RUNTIME_EX_ASSERT(
        width_loc.isValid(),
        RapidJSONUtils::createJsonParseError(
            root_loc,
            "\"" + std::string(JSONSchema_v1::kWidthProp) + "\" property is required."));
    RUNTIME_EX_ASSERT(width_loc.isUint(),
                      RapidJSONUtils::createJsonParseError(
                          width_loc,
                          "\"" + std::string(JSONSchema_v1::kWidthProp) +
                              "\" property needs to be an unsigned integer."));
    size_t width = width_loc.getUint();

    const auto height_loc = root_loc.getMember(JSONSchema_v1::kHeightProp);
    RUNTIME_EX_ASSERT(
        height_loc.isValid(),
        RapidJSONUtils::createJsonParseError(
            root_loc,
            "\"" + std::string(JSONSchema_v1::kHeightProp) + "\" property is required."));
    RUNTIME_EX_ASSERT(height_loc.isUint(),
                      RapidJSONUtils::createJsonParseError(
                          height_loc,
                          "\"" + std::string(JSONSchema_v1::kHeightProp) +
                              "\" property needs to be an unsigned integer."));
    size_t height = height_loc.getUint();

    setWidthHeight(width, height);

    //
    // Data table (DataRef in context)
    //
    std::array<std::vector<QueryDataTableJSONShPtr>,
               static_cast<size_t>(RefEventType::ALL)>
        dataEvents;
    {
      auto data_loc = root_loc.getMember(JSONSchema_v1::kDataProp);
      if (data_loc.isValid()) {
        RUNTIME_EX_ASSERT(data_loc.isArray(),
                          RapidJSONUtils::createJsonParseError(
                              data_loc,
                              "the \"" + std::string(JSONSchema_v1::kDataProp) +
                                  "\" member must be an array."));

        std::unordered_set<std::string> visitedNames;
        std::unordered_set<std::string> unvisitedNames;
        std::unordered_set<std::string> sourcedNames;
        unvisitedNames.reserve(_ctx->_dataTableMap.size());
        for (auto kv : _ctx->_dataTableMap) {
          unvisitedNames.insert(kv->getNameRef());
        }

        auto buildDataTable = [this, &dataEvents, &unvisitedNames, &visitedNames](
                                  const JSONLocation& json_loc,
                                  const std::string& tableName,
                                  const QueryDataTableBaseType baseDataType,
                                  const QueryDataTableType dataType) {
          auto dataTablePtr = _ctx->getDataTable(tableName);
          if (!dataTablePtr) {
            dataTablePtr = createDataTable(json_loc, *_ctx, tableName);
            auto dtPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataTablePtr);
            CHECK(dtPtr);
            _ctx->_dataTableMap.push_back(dtPtr);
          } else {
            // TODO(croot): data table is changing. Need to validate any previously
            // existing references. One way to do this is store a map of all objects
            // changing in-place in order to validate.
            if (dataTablePtr->getBaseType() != baseDataType ||
                dataTablePtr->getType() != dataType) {
              // completely new data table type, so destroy previous one and
              // build a new one from scratch.
              auto& nameLookup =
                  _ctx->_dataTableMap.get<QueryRendererContext::DataTableName>();
              auto itr = nameLookup.find(tableName);
              CHECK(itr != nameLookup.end());
              dataTablePtr = createDataTable(json_loc, *_ctx, tableName);
              auto dtPtr =
                  std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataTablePtr);
              CHECK(dtPtr);
              nameLookup.replace(itr, dtPtr);

              dataEvents[static_cast<size_t>(RefEventType::REPLACE)].push_back(dtPtr);
            } else {
              auto dataTableJSONPtr =
                  std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataTablePtr);
              CHECK(dataTableJSONPtr);
              if (dataTableJSONPtr->updateFromJSONObj(json_loc)) {
                dataEvents[static_cast<size_t>(RefEventType::UPDATE)].push_back(
                    dataTableJSONPtr);
              }
            }
          }

          unvisitedNames.erase(tableName);
          visitedNames.insert(std::move(tableName));
        };

        for (size_t i = 0; i < data_loc.size(); ++i) {
          const auto data_item_loc = data_loc[i];

          std::string tableName = getDataTableNameFromJSONObj(data_item_loc);
          if (sourcedNames.find(tableName) != sourcedNames.end()) {
            continue;
          }

          RUNTIME_EX_ASSERT(
              visitedNames.find(tableName) == visitedNames.end(),
              RapidJSONUtils::createJsonParseError(
                  data_item_loc,
                  "a data table with the name \"" + tableName + "\" already exists."));

          auto tableTypes = getDataTableTypesFromJSONObj(data_item_loc);
          if (tableTypes.second == QueryDataTableType::SOURCED) {
            auto sourcedTableName = getSourcedDataTableNameFromJSONObj(data_item_loc);
            if (visitedNames.find(sourcedTableName) == visitedNames.end()) {
              JSONLocation source_data_item_loc;
              size_t j = i + 1;
              for (; j < data_loc.size(); ++j) {
                source_data_item_loc = data_loc[j];
                auto newTableName = getDataTableNameFromJSONObj(source_data_item_loc);
                if (newTableName == sourcedTableName) {
                  break;
                }
              }

              RUNTIME_EX_ASSERT(j < data_loc.size(),
                                RapidJSONUtils::createJsonParseError(
                                    data_item_loc,
                                    "Source data reference \"" + sourcedTableName +
                                        "\" does not exist in the vega."));

              auto sourceTableTypes = getDataTableTypesFromJSONObj(source_data_item_loc);
              buildDataTable(source_data_item_loc,
                             sourcedTableName,
                             sourceTableTypes.first,
                             sourceTableTypes.second);
              sourcedNames.insert(sourcedTableName);
            }
          }

          buildDataTable(data_item_loc, tableName, tableTypes.first, tableTypes.second);
        }

        // now remove any unused tables that may be lingering around
        auto& nameLookup = _ctx->_dataTableMap.get<QueryRendererContext::DataTableName>();
        for (const auto& itr : unvisitedNames) {
          auto dataPtr = _ctx->getDataTable(itr);
          dataPtr->_markForDeletion();
          auto dataTableJSONPtr =
              std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataPtr);
          CHECK(dataTableJSONPtr);
          dataEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(
              dataTableJSONPtr);
          nameLookup.erase(itr);
        }
      } else {
        for (auto kv : _ctx->_dataTableMap) {
          auto dataPtr = _ctx->getDataTable(kv->getNameRef());
          dataPtr->_markForDeletion();
          auto dataTableJSONPtr =
              std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataPtr);
          CHECK(dataTableJSONPtr);
          dataEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(
              dataTableJSONPtr);
        }
        _ctx->_dataTableMap.clear();
      }
    }

    //
    // Projections
    //
    std::array<std::vector<ProjectionShPtr>, static_cast<size_t>(RefEventType::ALL)>
        projectionEvents;
    {
      auto proj_loc = root_loc.getMember(JSONSchema_v1::kProjProp);
      if (proj_loc.isValid()) {
        RUNTIME_EX_ASSERT(proj_loc.isArray(),
                          RapidJSONUtils::createJsonParseError(
                              proj_loc,
                              "the \"" + std::string(JSONSchema_v1::kProjProp) +
                                  "\" member must be an array."));

        ProjectionShPtr projPtr;
        std::unordered_set<std::string> visitedNames;
        std::unordered_set<std::string> unvisitedNames;
        unvisitedNames.reserve(_ctx->_projectionConfigMap.size());
        for (const auto& kv : _ctx->_projectionConfigMap) {
          unvisitedNames.insert(kv->getNameRef());
        }

        for (size_t i = 0; i < proj_loc.size(); ++i) {
          const auto proj_item_loc = proj_loc[i];
          std::string projectionName = getProjectionNameFromJSONObj(proj_item_loc);
          RUNTIME_EX_ASSERT(visitedNames.find(projectionName) == visitedNames.end(),
                            RapidJSONUtils::createJsonParseError(
                                proj_item_loc,
                                "a projection with the name \"" + projectionName +
                                    "\" already exists."));

          projPtr = _ctx->getProjection(projectionName);
          if (!projPtr) {
            projPtr = createProjection(proj_item_loc, *_ctx, projectionName);
            _ctx->_projectionConfigMap.push_back(projPtr);
          } else {
            // update from JSON obj
            // TODO(adb): if we template the projection based on data type, we may need to
            // match the scale ptr type checking below
            if (projPtr->updateFromJSONObj(proj_item_loc)) {
              projectionEvents[static_cast<size_t>(RefEventType::UPDATE)].push_back(
                  projPtr);
            }
          }

          unvisitedNames.erase(projectionName);
          visitedNames.insert(std::move(projectionName));
        }
        // remove any unused projections that may be lingering around
        auto& projNameLookup =
            _ctx->_projectionConfigMap.get<QueryRendererContext::ProjectionName>();
        for (const auto& unvisitedName : unvisitedNames) {
          projPtr = _ctx->getProjection(unvisitedName);
          projNameLookup.erase(unvisitedName);
          projectionEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(projPtr);
        }

      } else {
        for (const auto& kv : _ctx->_projectionConfigMap) {
          const auto projPtr = _ctx->getProjection(kv->getNameRef());
          projectionEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(projPtr);
        }
        _ctx->_projectionConfigMap.clear();
      }
    }

    //
    // Scales
    //
    std::array<std::vector<ScaleShPtr>, static_cast<size_t>(RefEventType::ALL)>
        scaleEvents;
    {
      auto scale_loc = root_loc.getMember(JSONSchema_v1::kScaleProp);
      if (scale_loc.isValid()) {
        RUNTIME_EX_ASSERT(scale_loc.isArray(),
                          RapidJSONUtils::createJsonParseError(
                              scale_loc,
                              "the \"" + std::string(JSONSchema_v1::kScaleProp) +
                                  "\" member must be an array."));

        ScaleShPtr scalePtr;
        std::unordered_set<std::string> visitedNames;
        std::unordered_set<std::string> unvisitedNames;
        unvisitedNames.reserve(_ctx->_scaleConfigMap.size());
        for (auto& kv : _ctx->_scaleConfigMap) {
          unvisitedNames.insert(kv->getNameRef());
        }

        for (size_t i = 0; i < scale_loc.size(); ++i) {
          const auto scale_item_loc = scale_loc[i];
          std::string scaleName = getScaleNameFromJSONObj(scale_item_loc);

          RUNTIME_EX_ASSERT(
              visitedNames.find(scaleName) == visitedNames.end(),
              RapidJSONUtils::createJsonParseError(
                  scale_item_loc,
                  "a scale with the name \"" + scaleName + "\" already exists."));

          scalePtr = _ctx->getScale(scaleName);

          if (!scalePtr) {
            scalePtr = createScale(scale_item_loc, *_ctx, scaleName);
            CHECK(scalePtr);
            _ctx->_scaleConfigMap.push_back(scalePtr);

            // TODO(croot): add an Add event type?
          } else {
            // TODO(croot): scale config is changing. Need to validate any previously
            // existing references. One way to do this is store a map of all objects
            // changing in-place in order to validate.
            auto currScaleType = getScaleTypeFromJSONObj(scale_item_loc);
            auto currAccumRender = scalePtr->getAccumRender();
            auto currAccumType = currAccumRender ? currAccumRender->getType()
                                                 : AccumulatorType::kUndefined;
            QueryDataType rangeDataType;
            if (scalePtr->getType() != currScaleType ||
                currAccumType != getScaleAccumulatorTypeFromJSONObj(scale_item_loc) ||
                scalePtr->getDomainDataType() !=
                    getScaleDomainDataTypeFromJSONObj(
                        scale_item_loc, *_ctx, currScaleType) ||
                (rangeDataType = scalePtr->getRangeDataType()) !=
                    getScaleRangeDataTypeFromJSONObj(
                        scale_item_loc, *_ctx, currScaleType) ||
                (rangeDataType == QueryDataType::COLOR &&
                 getScaleRangeColorTypeFromJSONObj(scale_item_loc).first !=
                     scalePtr->getRangeColorType())) {
              // completely new scale type, so destroy previous one and
              // build a new one from scratch.

              auto& nameLookup =
                  _ctx->_scaleConfigMap.get<QueryRendererContext::ScaleName>();
              auto itr = nameLookup.find(scaleName);
              CHECK(itr != nameLookup.end());
              auto prevScalePtr = *itr;
              scalePtr = createScale(scale_item_loc, *_ctx, scaleName);
              nameLookup.replace(itr, scalePtr);
              prevScalePtr->markForDeletion();

              scaleEvents[static_cast<size_t>(RefEventType::REPLACE)].push_back(scalePtr);
            } else {
              if (scalePtr->updateFromJSONObj(scale_item_loc)) {
                scaleEvents[static_cast<size_t>(RefEventType::UPDATE)].push_back(
                    scalePtr);
              }
            }
          }

          unvisitedNames.erase(scaleName);
          visitedNames.insert(std::move(scaleName));
        }

        // now remove any unused scales that may be lingering around
        auto& scaleNameLookup =
            _ctx->_scaleConfigMap.get<QueryRendererContext::ScaleName>();
        for (const auto& unvisitedName : unvisitedNames) {
          scalePtr = _ctx->getScale(unvisitedName);
          scalePtr->markForDeletion();
          scaleNameLookup.erase(unvisitedName);
          _ctx->_accumulatorScales.erase(unvisitedName);
          scaleEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(scalePtr);
        }

      } else {
        for (auto& kv : _ctx->_scaleConfigMap) {
          const auto scalePtr = _ctx->getScale(kv->getNameRef());
          scalePtr->markForDeletion();
          _ctx->_accumulatorScales.erase(kv->getNameRef());
          scaleEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(scalePtr);
        }
        _ctx->_scaleConfigMap.clear();
      }
    }

    //
    // Marks
    //
    {
      auto mark_loc = root_loc.getMember(JSONSchema_v1::kMarkProp);
      if (mark_loc.isValid()) {
        RUNTIME_EX_ASSERT(mark_loc.isArray(),
                          RapidJSONUtils::createJsonParseError(
                              mark_loc,
                              "the \"" + std::string(JSONSchema_v1::kMarkProp) +
                                  "\" member must be an array"));

        size_t i;
        for (i = 0; i < mark_loc.size(); ++i) {
          const auto mark_item_loc = mark_loc[i];
          if (i == _ctx->_markConfigs.size()) {
            _ctx->_markConfigs.emplace_back(createMark(mark_item_loc, *_ctx));
          } else {
            // do an update
            if (_ctx->_markConfigs[i]->getType() !=
                getMarkTypeFromJSONObj(mark_item_loc)) {
              _ctx->_markConfigs[i] = createMark(mark_item_loc, *_ctx);
            } else {
              _ctx->_markConfigs[i]->updateFromJSONObj(mark_item_loc);
            }
          }
        }

        if (i < _ctx->_markConfigs.size()) {
          _ctx->_markConfigs.resize(i);
        }
      } else {
        _ctx->_markConfigs.clear();
      }
    }

    // setting ownership of the json document to the ctx.
    // NOTE: jsonDocumentPtr should not be used after this point
    _ctx->_jsonCache = std::move(jsonDocumentPtr);

    // now fire events so dependencies are cleaned and validated
    for (size_t i = 0; i < dataEvents.size(); ++i) {
      for (auto& dataPtr : dataEvents[i]) {
        _ctx->fireRefEvent(static_cast<RefEventType>(i), dataPtr);
      }
    }

    for (size_t i = 0; i < projectionEvents.size(); ++i) {
      for (auto& projectionPtr : projectionEvents[i]) {
        _ctx->fireRefEvent(static_cast<RefEventType>(i), projectionPtr);
      }
    }

    for (size_t i = 0; i < scaleEvents.size(); ++i) {
      for (auto& scalePtr : scaleEvents[i]) {
        _ctx->fireRefEvent(static_cast<RefEventType>(i), scalePtr);
      }
    }

    // validate the render order after all updates
    std::unordered_set<std::string> visitedAccumulators;
    std::string activeAccumulator, currAccumulator;

    for (size_t i = 0; i < _ctx->_markConfigs.size(); ++i) {
      if (_ctx->_markConfigs[i]->hasAccumulator()) {
        currAccumulator = _ctx->_markConfigs[i]->getAccumulatorScaleName();
        if (activeAccumulator != currAccumulator) {
          activeAccumulator = currAccumulator;
          auto rtnPair = visitedAccumulators.insert(currAccumulator);
          RUNTIME_EX_ASSERT(
              rtnPair.second,
              "Invalid render order. All geometry layers that use accumulator scales "
              "must be rendered "
              "one after the other. There are at least 2 layers using the accumulator "
              "scale \"" +
                  currAccumulator +
                  "\" that are separated by layers not using this accumulator.");
        }
      } else {
        activeAccumulator = "";
      }
    }
  }

  // now update the data
  _ctx->_updateConfigGpuResources();

  // now update the pbo, if it is active, to ensure it is in alignment
  // with the used gpus after configuration.. this must be donw
  // after the gpu resources update above.
  _updatePbo();

  _ctx->_postJSONUpdate();
}

void QueryRenderer::setWidthHeight(size_t width, size_t height) {
  RUNTIME_EX_ASSERT(
      width >= 0 && height >= 0,
      std::string(_ctx->getRenderSession()) + ": Cannot set a negative width/height.");

  _ctx->_setWidthHeight(width, height);
  _resizeFramebuffers(width, height);

  if (_ctx->doHitTest()) {
    // resize the cpu-bound pixels that store the ids per-pixel
    if (!_id1APixels) {
      _id1APixels.reset(new Array2dui(width, height));
    } else {
      _id1APixels->resize(width, height);
    }

    if (!_id1BPixels) {
      _id1BPixels.reset(new Array2dui(width, height));
    } else {
      _id1BPixels->resize(width, height);
    }

    if (!_id2Pixels) {
      _id2Pixels.reset(new Array2di(width, height));
    } else {
      _id2Pixels->resize(width, height);
    }

    if (_pbo1A) {
      CHECK(_pbo2);
      auto& qrmPerGpuData = _ctx->getRootGpuCache().getRootPerGpuData();
      auto itr = qrmPerGpuData.find(_pboGpu);
      CHECK(itr != qrmPerGpuData.end());

      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&(*itr)->getDeviceContext(),
                                                         false);
      _pbo1A->resize(width, height);
      if (_pbo1B) {
        _pbo1B->resize(width, height);
      }
      _pbo2->resize(width, height);
    }
  }
}

void QueryRenderer::setJSONConfig(const std::string& configJSON, bool forceUpdate) {
  try {
    _initFromJSON(configJSON, forceUpdate);
  } catch (const ::GfxDriver::OutOfGpuMemoryError& e) {
    _clearAll();
    throw e;
  } catch (const ::GfxDriver::RenderError& e) {
    _clearAll(true);
    throw e;
  } catch (const std::exception& e) {
    _clearAll(true);
    throw std::runtime_error(e.what());
  }
}

void QueryRenderer::updateResultsPostQuery(Executor* executor) {
  try {
    // now update the query result buffers
    _ctx->executor_ = executor;
  } catch (const ::GfxDriver::OutOfGpuMemoryError& e) {
    _clearAll();
    throw e;
  } catch (const ::GfxDriver::RenderError& e) {
    _clearAll(true);
    throw e;
  } catch (const std::exception& e) {
    _clearAll(true);
    throw std::runtime_error(e.what());
  }
}

void QueryRenderer::setQueryExecutionParams(
    Executor* executor,
    QueryParseCB parseFunc,
    QueryExecCB execFunc,
    std::shared_ptr<RenderQueryExecuteTimer>& renderTimer,
    const int16_t nodeIdx) {
  _ctx->executor_ = executor;
  _ctx->parseFunc_ = parseFunc;
  _ctx->execFunc_ = execFunc;
  _ctx->renderTimer_ = renderTimer;

  CHECK(nodeIdx >= QueryRenderManager::NON_DISTRIBUTED_NODE_IDX &&
        nodeIdx <= QueryRenderManager::AGGREGATOR_NODE_IDX);
  _ctx->nodeIdx_ = nodeIdx;
}

void QueryRenderer::unsetQueryExecutionParams() {
  _ctx->executor_ = nullptr;
  _ctx->execFunc_ = nullptr;
  _ctx->renderTimer_ = nullptr;
  _ctx->nodeIdx_ = -1;

  _releaseLineOrPolyBuffers();

  // TODO(croot): We could add a method to RowSetMemoryOwner to clear out everything
  // but the data needed for string dictionary proxies and clear out that data
  // here. RowSetMemoryOwner objects are being held onto by BaseQueryDataTableSQLJSON
  // objects to handle dictionary string id lookups later on, so there's no need
  // for the other data anymore
}

void QueryRenderer::_update() {
  _ctx->_update();
}

void QueryRenderer::_createPbo(const std::set<GpuId>& usedGpus,
                               int width,
                               int height,
                               bool makeContextInactive) {
  CHECK(!_pbo1A && !_pbo1B && !_pbo2);

  auto itr = usedGpus.begin();
  if (itr != usedGpus.end()) {
    auto& qrmGpuCache = _ctx->getRootGpuCache();
    auto& qrmPerGpuData = qrmGpuCache.getRootPerGpuData();
    auto qrmItr = qrmPerGpuData.find(*itr);
    CHECK(qrmItr != qrmPerGpuData.end());

    if (usedGpus.size() > 1) {
      qrmItr = qrmPerGpuData.find(qrmGpuCache.getCompositorGpuId());
      CHECK(qrmItr != qrmPerGpuData.end());
    }

    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&(*qrmItr)->getDeviceContext(),
                                                       makeContextInactive);

    auto widthToUse = (width < 0 ? _ctx->getWidth() : width);
    auto heightToUse = (height < 0 ? _ctx->getHeight() : height);
    _pbo1Awk = (*qrmItr)->getInactiveRowIdMapPbo(widthToUse, heightToUse);
    _pbo1A = _pbo1Awk.lock();
    _pbo1Bwk = (*qrmItr)->getInactiveRowIdMapPbo(widthToUse, heightToUse);
    _pbo1B = _pbo1Bwk.lock();
    _pbo2wk = (*qrmItr)->getInactiveTableIdMapPbo(widthToUse, heightToUse);
    _pbo2 = _pbo2wk.lock();

    _pboGpu = (*qrmItr)->getGpuId();
  }
}

void QueryRenderer::_releasePbo(bool makeContextInactive) {
  if (_pbo1A || _pbo1B || _pbo2) {
    auto& qrmPerGpuData = _ctx->getRootGpuCache().getRootPerGpuData();

    auto itr = qrmPerGpuData.find(_pboGpu);
    CHECK(itr != qrmPerGpuData.end())
        << "Couldn't find gpu data for gpuid: " << _pboGpu << ". Can't release pb";

    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&(*itr)->getDeviceContext(),
                                                       makeContextInactive);

    if (_pbo1A) {
      _pbo1A = nullptr;
      (*itr)->setRowIdMapPboInactive(_pbo1Awk);
    }

    if (_pbo1B) {
      _pbo1B = nullptr;
      (*itr)->setRowIdMapPboInactive(_pbo1Bwk);
    }

    if (_pbo2) {
      _pbo2 = nullptr;
      (*itr)->setTableIdMapPboInactive(_pbo2wk);
    }

    _pboGpu = EMPTY_GPUID;
  }
}

void QueryRenderer::_updatePbo() {
  if (_pbo1A || _pbo1B || _pbo2) {
    auto gpuIds = _ctx->getUsedGpus();

    bool deletePBO =
        (!gpuIds.size() || (gpuIds.size() == 1 && _pboGpu != *gpuIds.begin()));
    if (!deletePBO && gpuIds.size() > 1) {
      auto& rootCache = _ctx->getRootGpuCache();
      auto& qrmPerGpuData = rootCache.getRootPerGpuData();
      auto itr = qrmPerGpuData.find(_pboGpu);
      CHECK(itr != qrmPerGpuData.end());
      if (rootCache.getCompositorGpuId() != _pboGpu) {
        deletePBO = true;
      }
    }

    if (deletePBO) {
      _releasePbo();
    }
  }
}

void QueryRenderer::_releaseLineOrPolyBuffers() {
  // first tell all the data tables to release their shared ptrs to any
  // line/poly buffers, so that they are then ONLY owned by their pools
  for (auto dataPtr : _ctx->_dataTableMap) {
    auto ldtPtr = std::dynamic_pointer_cast<SqlQueryLineDataTableJSON>(dataPtr);
    if (ldtPtr) {
      ldtPtr->_cleanupGpuResources();
    } else {
      auto pdtPtr = std::dynamic_pointer_cast<SqlQueryPolyDataTableJSON>(dataPtr);
      if (pdtPtr) {
        pdtPtr->_cleanupGpuResources();
      }
    }
  }

  // then actually inactivate the buffer resources via their pools
  // and forget the buffer pointers completely
  auto& qrmPerGpuData = _ctx->getRootGpuCache().getRootPerGpuData();
  for (auto& dataPtr : qrmPerGpuData) {
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&dataPtr->getDeviceContext(),
                                                       false);
    dataPtr->releaseLineAndPolyBuffers();
  }
}

void QueryRenderer::renderPasses(const RootPerGpuDataMap& qrmPerGpuData,
                                 const QueryRendererContext& ctx,
                                 const std::set<GpuId>& usedGpus,
                                 PerPassGpuCBFunc perPassGpuCB,
                                 PassCompleteCBFunc passCompleteCB) {
  ScaleShPtr activeAccumScale, prevAccumScale, currAccumScale;
  int accumulatorCnt = 0;
  int passCnt = 0;
  int gpuCnt = 0;
  auto width = ctx.getWidth();
  auto height = ctx.getHeight();
  auto doHitTest = ctx.doHitTest();
  auto doDepthTest = ctx.doDepthTest();
  std::set<GpuId> passGpus;

  // FIXME(scb): Replace all Scale with ScaleAccumRender throughout
  for (size_t i = 0; i < ctx._markConfigs.size(); ++i) {
    currAccumScale = ctx._markConfigs[i]->getAccumulatorScale();
    if (activeAccumScale) {
      if (activeAccumScale != currAccumScale) {
        // finish the accumulation by running the blending pass
        // accumulationPassCompleteCB(scalePtr);
        if (passCompleteCB) {
          passCompleteCB(usedGpus,
                         passGpus,
                         width,
                         height,
                         doHitTest,
                         doDepthTest,
                         passCnt++,
                         activeAccumScale);
        }
        prevAccumScale = activeAccumScale;
        passGpus.clear();
        accumulatorCnt = 0;
      } else {
        accumulatorCnt++;
      }
    } else if (currAccumScale) {
      prevAccumScale = nullptr;
    } else {
      prevAccumScale = nullptr;
      accumulatorCnt = 0;
    }
    activeAccumScale = currAccumScale;

    gpuCnt = 0;
    for (auto gpuId : usedGpus) {
      auto itr = qrmPerGpuData.find(gpuId);
      CHECK(itr != qrmPerGpuData.end());
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&(*itr)->getDeviceContext(),
                                                         false);

      if (prevAccumScale) {
        prevAccumScale->getAccumRender()->postRender(gpuId);
      }

      if (accumulatorCnt == 0 && activeAccumScale) {
        activeAccumScale->getAccumRender()->preRender(gpuId);
      }

      auto glContext = OpenGLContext::getGLFromDevice((*itr)->getDeviceContext());
      CHECK(glContext != nullptr);

      auto framebufferPtr = (*itr)->getRenderFramebuffer();

      RUNTIME_EX_ASSERT(framebufferPtr != nullptr,
                        "QueryRenderer " + std::string(ctx.getRenderSession()) +
                            ": The framebuffer is not initialized for gpu " +
                            std::to_string(gpuId) + ". Cannot render.");

      // need to set the hit test / depth test before the bindToDeviceContext()
      // TODO(scb) - This is pipeline state

      if (i == 0) {
        framebufferPtr->setHitTest(doHitTest);
        framebufferPtr->setDepthTest(doDepthTest);

        // TODO(croot): enable a push/pop state stack for the DeviceContext state...
        glContext->enable(GL_BLEND);
        glContext->setEnabled(
            GL_MULTISAMPLE,
            !activeAccumScale);  // multi-sample only when not accumulating
        glContext->setBlendEquation(GL_FUNC_ADD);
        glContext->setBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

        glContext->disable(GL_DEPTH_TEST);

        glContext->setViewport(0, 0, ctx.getWidth(), ctx.getHeight());
        glContext->setClearColor(0, 0, 0, 0);
      }

      framebufferPtr->bind();

      if (i == 0 || usedGpus.size() > 1 || ctx.isLeafRender()) {
        // clear framebuffer on first pass thru or on every pass if there are more than 1
        // gpus or doing a leaf render (the compositor/aggregator will handle the
        // composite after every pass, and therefore the render framebuffer should be
        // cleared every pass)
        glContext->clearAll();
      }

      // TODO(croot): only draw geom on this gpu if the geom is configured to use
      // this gpu
      if (ctx._markConfigs[i]->draw(glContext, gpuId)) {
        passGpus.insert(gpuId);
      }

#if 0
      // CROOT test/debug code
      std::shared_ptr<unsigned char> pixelsPtr;
      auto outputFbo = (*itr)->getAntiAliasingFramebuffer();
      framebufferPtr->blitToFramebuffer(*outputFbo, 0, 0, width, height, true, false, false);
      pixelsPtr = outputFbo->readColorBuffer(0, 0, width, height);
      PngData pngData(width, height, pixelsPtr);
      pngData.writeToFile("render_" + std::to_string(i) + "_" + std::to_string(gpuId) + ".png");
#endif

      if (perPassGpuCB) {
        perPassGpuCB((*itr)->getDeviceContext(),
                     *framebufferPtr,
                     width,
                     height,
                     doHitTest,
                     doDepthTest,
                     gpuCnt++,
                     activeAccumScale ? activeAccumScale->getAccumRender() : nullptr,
                     accumulatorCnt);
      }
    }

    if (!activeAccumScale) {
      if (passCompleteCB) {
        passCompleteCB(usedGpus,
                       passGpus,
                       width,
                       height,
                       doHitTest,
                       doDepthTest,
                       passCnt++,
                       activeAccumScale);
      }
      passGpus.clear();
    }

    // NOTE: We're not swapping buffers because we're using pbuffers
  }

  if (activeAccumScale) {
    // finish the accumulation by running the blending pass
    // accumulationPassCompleteCB(scalePtr)
    if (passCompleteCB) {
      passCompleteCB(usedGpus,
                     passGpus,
                     width,
                     height,
                     doHitTest,
                     doDepthTest,
                     passCnt++,
                     activeAccumScale);
    }
    passGpus.clear();

    for (auto gpuId : usedGpus) {
      auto itr = qrmPerGpuData.find(gpuId);
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&(*itr)->getDeviceContext(),
                                                         false);
      activeAccumScale->getAccumRender()->postRender(gpuId);
    }
  }
}

void QueryRenderer::render(bool inactivateDeviceOnThread) {
  _render(_ctx->getUsedGpus(), inactivateDeviceOnThread);
}

void QueryRenderer::_render(const std::set<GpuId>& usedGpus,
                            const bool inactivateDeviceOnThread) {
  try {
    // update everything marked dirty before rendering
    _update();

    if (_ctx->doHitTest() && (!_pbo1A || !_pbo1B || !_pbo2)) {
      _createPbo(usedGpus);
    }

    int numGpusToRender = usedGpus.size();
    if (numGpusToRender) {
      auto& qrmGpuCache = _ctx->getRootGpuCache();
      auto& qrmPerGpuData = qrmGpuCache.getRootPerGpuData();
      auto qrmItr = qrmPerGpuData.find((*usedGpus.begin()));
      CHECK(qrmItr != qrmPerGpuData.end());
      if (numGpusToRender == 1) {
        auto glContext = OpenGLContext::getGLFromDevice((*qrmItr)->getDeviceContext());
        auto usedFbo = (*qrmItr)->getRenderFramebuffer();
        CHECK(usedFbo);
        QueryRenderer::renderPasses(
            qrmPerGpuData,
            *_ctx,
            {(*qrmItr)->getGpuId()},
            nullptr,
            [&glContext, usedFbo](const std::set<GpuId>&,
                                  const std::set<GpuId>&,
                                  size_t,
                                  size_t,
                                  bool,
                                  bool,
                                  int,
                                  ScaleShPtr& accumulatorScalePtr) {
              if (accumulatorScalePtr && accumulatorScalePtr->getAccumRender()) {
                accumulatorScalePtr->getAccumRender()->render(
                    glContext, glContext->getGpuId(), *usedFbo);
              }
            });

        auto aaFbo = _runAntialiasingPass(*qrmItr, *usedFbo);
        if (usedFbo->getNumSamples() > 1) {
          usedFbo = aaFbo;
        }

        if (_ctx->doHitTest()) {
          CHECK(_id1APixels && _id2Pixels && _pbo1A && _pbo2 &&
                usedFbo->getDeviceContext().getGpuId() == _pboGpu);
          usedFbo->copyRowIdBufferToPbo(_pbo1A, true);
          if (_id1BPixels && _pbo1B) {
            usedFbo->copyRowIdBufferToPbo(_pbo1B, false);
          }
          usedFbo->copyTableIdBufferToPbo(_pbo2);
        }
      } else {
        auto compId = qrmGpuCache.getCompositorGpuId();
        if (compId != (*qrmItr)->getGpuId()) {
          qrmItr = qrmPerGpuData.find(compId);
          CHECK(qrmItr != qrmPerGpuData.end());
        }

        auto compositor_ptr = qrmGpuCache.getCompositorPtr();
        CHECK(compositor_ptr);

        auto usedFbo = compositor_ptr->render(this, usedGpus);
        auto aaFbo = _runAntialiasingPass(*qrmItr, *usedFbo);
        if (usedFbo->getNumSamples() > 1) {
          usedFbo = aaFbo;
        }

        if (_ctx->doHitTest()) {
          CHECK(_id1APixels && _id2Pixels && _pbo1A && _pbo2 &&
                usedFbo->getDeviceContext().getGpuId() == _pboGpu);
          ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&usedFbo->getDeviceContext(),
                                                             false);

          usedFbo->copyRowIdBufferToPbo(_pbo1A, true);
          if (_id1BPixels && _pbo1B) {
            usedFbo->copyRowIdBufferToPbo(_pbo1B, false);
          }
          usedFbo->copyTableIdBufferToPbo(_pbo2);
        }
      }

      _idPixelsDirty = true;
    }

    // TODO(scb) ContextGuard
    if (inactivateDeviceOnThread) {
      auto currDevice = GfxDriver::DeviceContext::getCurrentThreadDevice();
      if (currDevice) {
        currDevice->makeInactive();
      }
    }

  } catch (const ::GfxDriver::OutOfGpuMemoryError& e) {
    _clearAll();
    throw e;
  } catch (const ::GfxDriver::RenderError& e) {
    _clearAll(true);
    throw e;
  } catch (const std::exception& e) {
    _clearAll(true);
    throw std::runtime_error(e.what());
  }
}

QueryFramebuffer* QueryRenderer::_runAntialiasingPass(const RootPerGpuDataUqPtr& gpuData,
                                                      QueryFramebuffer& rndrFbo) {
  auto aaPassPtr = gpuData->getSMAAPassPtr();
  auto glContext = OpenGLContext::getGLFromDevice(gpuData->getDeviceContext());
  auto outputFbo = gpuData->getAntiAliasingFramebuffer();
  CHECK(aaPassPtr && glContext->getGpuId() == gpuData->getGpuId() && outputFbo);

  auto inFbo = rndrFbo.getFramebuffer();
  auto outFbo = outputFbo->getFramebuffer();
  const auto width = _ctx->getWidth();
  const auto height = _ctx->getHeight();
  aaPassPtr->runPass(width, height, glContext, inFbo, outFbo);

  // TODO(croot): should this be in QueryRenderSMAAPass::runPass?
  if (rndrFbo.getNumSamples() > 1) {
    CHECK_EQ(outputFbo->getNumSamples(), 1);
    // only need to blit the id buffers
    rndrFbo.blitToFramebuffer(*outputFbo, 0, 0, width, height, false, true, false);
  }
  return outputFbo;
}

namespace {

std::shared_ptr<uint8_t> getConcatenatedColorSampleBuffers(
    const RootPerGpuDataUqPtr& gpuData,
    QueryFramebuffer& rndrFbo,
    int width,
    int height) {
  auto num_samples = rndrFbo.getNumSamples();
  CHECK_GT(num_samples, 1);

  auto aaPassPtr = gpuData->getSMAAPassPtr();
  CHECK(aaPassPtr);
  auto glContext = OpenGLContext::getGLFromDevice(gpuData->getDeviceContext());
  CHECK(glContext->getGpuId() == gpuData->getGpuId());

  CHECK_LE(width, (int)rndrFbo.getWidth());
  CHECK_LE(height, (int)rndrFbo.getHeight());
  auto glFramebuffer = rndrFbo.getFramebuffer();
  aaPassPtr->runSeparateMSPass(width, height, glContext, glFramebuffer);

  auto separateMSTextures = aaPassPtr->getSeparateMSTextures();
  CHECK_EQ(separateMSTextures.size(), num_samples);

  std::shared_ptr<uint8_t> concatenated_pixels(
      new unsigned char[width * height * 4 * num_samples],
      std::default_delete<uint8_t[]>());

  // fetch textures and copy to output
  for (uint32_t i = 0; i < num_samples; i++) {
    // validate texture format
    CHECK(separateMSTextures[i]->getPixelFormat() == PixelFormat::kRGBA8);

    // fetch texture to its area in the buffer
    uint8_t* sample_pixels = concatenated_pixels.get() + (width * height * 4 * i);
    size_t buf_size = width * height * 4;
    separateMSTextures[i]->getPixels(
        width, height, PixelFormat::kRGBA8, sample_pixels, buf_size);
  }

  // this contains all the sample images, one after the other
  return concatenated_pixels;
}

}  // namespace

RawRenderData QueryRenderer::renderRawData() {
  try {
    // update everything marked dirty before rendering
    _update();

    auto usedGpus = _ctx->getUsedGpus();
    if (_ctx->doHitTest() && (!_pbo1A || !_pbo1B || !_pbo2)) {
      _createPbo(usedGpus);
    }

    RawRenderData rtn(_ctx->getWidth(), _ctx->getHeight());

    int numGpusToRender = usedGpus.size();
    if (numGpusToRender) {
      auto& qrmGpuCache = _ctx->getRootGpuCache();
      auto& qrmPerGpuData = qrmGpuCache.getRootPerGpuData();
      auto qrmItr = qrmPerGpuData.find((*usedGpus.begin()));
      CHECK(qrmItr != qrmPerGpuData.end());

      QueryFramebuffer* final_id_fbo = nullptr;

      if (numGpusToRender == 1) {
        const auto& deviceContext = (*qrmItr)->getDeviceContext();

        auto render_fbo = (*qrmItr)->getRenderFramebuffer();
        auto aa_fbo = (*qrmItr)->getAntiAliasingFramebuffer();

        // default to this unless changed
        final_id_fbo = render_fbo;

        QueryRenderer::renderPasses(
            qrmPerGpuData,
            *_ctx,
            {(*qrmItr)->getGpuId()},
            nullptr,
            // TODO(scb): while the lambda works, the level of flexibility it provides
            // seems unnecessary? It seems like this could (and should) be reorganized to
            // support a more context driven render flow, where we setup a context class.
            // This will likely be necessary for Vulkan support anyway, since this will
            // all have to be baked into a Pipeline.
            [&qrmItr, &aa_fbo, &deviceContext, &rtn, &render_fbo, &final_id_fbo](
                const std::set<GpuId>& renderUsedGpus,
                const std::set<GpuId>& passUsedGpus,
                size_t width,
                size_t height,
                bool doHitTest,
                bool doDepthTest,
                int passCnt,
                ScaleShPtr& accumulatorScalePtr) {
              if (passUsedGpus.size()) {
                render_fbo->bind();
                CHECK(passUsedGpus.size() == 1);

                std::shared_ptr<uint32_t> rowIdA, rowIdB;
                std::shared_ptr<int32_t> tableId;

                if (accumulatorScalePtr && accumulatorScalePtr->getAccumRender()) {
                  auto& textures =
                      accumulatorScalePtr->getAccumRender()->getTextureArrayRef(
                          deviceContext.getGpuId());
                  CHECK(textures.size());
                  auto txWidth = textures[0]->getWidth();
                  auto txHeight = textures[0]->getHeight();
                  CHECK(width <= txWidth && height <= txHeight)
                      << width << " > " << txWidth << " or " << height << " > "
                      << txHeight;
                  auto txArea = txWidth * txHeight;
                  std::vector<uint32_t> accumTextureData(txArea * textures.size());
                  uint32_t* rawDataPtr = &accumTextureData[0];
                  for (size_t i = 0; i < textures.size(); ++i, rawDataPtr += txArea) {
                    CHECK(textures[i]->getWidth() == txWidth &&
                          textures[i]->getHeight() <= txHeight)
                        << i << ": " << textures[i]->getWidth() << " != " << txWidth
                        << " or " << textures[i]->getHeight() << " != " << txHeight;
                    textures[i]->getPixels(PixelFormat::kR32UI,
                                           rawDataPtr,
                                           sizeof(uint32_t) * txWidth * txHeight);
                  }

                  if (doHitTest) {
                    if (render_fbo->getNumSamples() > 1) {
                      render_fbo->blitToFramebuffer(*aa_fbo, 0, 0, width, height, false);

                      rowIdA = aa_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      rowIdB = aa_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      tableId = aa_fbo->readTableIdBuffer(0, 0, width, height);

                      final_id_fbo = aa_fbo;
                    } else {
                      rowIdA = render_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      rowIdB = render_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      tableId = render_fbo->readTableIdBuffer(0, 0, width, height);
                    }
                  }

                  rtn.addAccumulationRenderPass(passCnt,
                                                width,
                                                height,
                                                txWidth,
                                                txHeight,
                                                textures.size(),
                                                accumTextureData,
                                                rowIdA,
                                                rowIdB,
                                                tableId);
                } else {
                  if (render_fbo->getNumSamples() > 1) {
                    //
                    // AA on
                    //

                    // get IDs
                    if (doHitTest) {
                      render_fbo->blitToFramebuffer(
                          *aa_fbo, 0, 0, width, height, false, true, false);

                      rowIdA = aa_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      rowIdB = aa_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      tableId = aa_fbo->readTableIdBuffer(0, 0, width, height);

                      final_id_fbo = aa_fbo;
                    }

                    // get color
                    auto pixels = getConcatenatedColorSampleBuffers(
                        *qrmItr, *render_fbo, width, height);

                    // add pass
                    rtn.addColorRenderPass(passCnt,
                                           width,
                                           height,
                                           4,
                                           render_fbo->getNumSamples(),
                                           pixels,
                                           rowIdA,
                                           rowIdB,
                                           tableId);
                  } else {
                    //
                    // AA off
                    //

                    // get IDs
                    if (doHitTest) {
                      rowIdA = render_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      rowIdB = render_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      tableId = render_fbo->readTableIdBuffer(0, 0, width, height);
                    }

                    // get color
                    auto pixels = render_fbo->readColorBuffer(0, 0, width, height);

                    // add pass
                    rtn.addColorRenderPass(
                        passCnt, width, height, 4, 1, pixels, rowIdA, rowIdB, tableId);
                  }
                }
                deviceContext.setClearColor(0, 0, 0, 0);
                deviceContext.clearAll();
              } else {
                rtn.addEmptyRenderPass(passCnt, width, height);
              }
            });
      } else {
        auto compId = qrmGpuCache.getCompositorGpuId();
        if (compId != (*qrmItr)->getGpuId()) {
          qrmItr = qrmPerGpuData.find(compId);
          CHECK(qrmItr != qrmPerGpuData.end());
        }

        auto compositorPtr = qrmGpuCache.getCompositorPtr();
        CHECK(compositorPtr);

        auto aa_fbo = (*qrmItr)->getAntiAliasingFramebuffer();

        final_id_fbo = compositorPtr->render(
            this,
            usedGpus,
            nullptr,
            [&qrmItr, &rtn, &aa_fbo, &compositorPtr](
                const std::set<GpuId>& renderUsedGpus,
                const std::set<GpuId>& passUsedGpus,
                size_t width,
                size_t height,
                bool doHitTest,
                bool doDepthTest,
                int passCnt,
                ScaleShPtr& accumulatorScalePtr) {
              if (passUsedGpus.size()) {
                const auto& deviceContext = compositorPtr->getDeviceContext();
                ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&deviceContext, false);

                auto compositor_fbo = compositorPtr->getFramebuffer();
                compositor_fbo->bind();

                std::shared_ptr<uint32_t> rowIdA, rowIdB;
                std::shared_ptr<int32_t> tableId;

                if (accumulatorScalePtr) {
                  // copy accumulation buffers
                  auto textureArray = compositorPtr->getAccumulationTextureArrayPtr();
                  auto txWidth = textureArray->getWidth();
                  auto txHeight = textureArray->getHeight();
                  auto txDepth = textureArray->getDepth();
                  CHECK(width <= txWidth && height <= txHeight)
                      << width << " > " << txWidth << " or " << height << " > "
                      << txHeight;
                  std::vector<uint32_t> textureArrayData(txWidth * txHeight * txDepth);
                  auto bufferSize = txWidth * txHeight * txDepth * sizeof(uint32_t);
                  textureArray->getPixels(
                      PixelFormat::kR32UI, &textureArrayData[0], bufferSize);

                  if (doHitTest) {
                    if (compositor_fbo->getNumSamples() > 1) {
                      // BLIT the IDs to the single-sample AA FBO
                      compositor_fbo->blitToFramebuffer(
                          *aa_fbo, 0, 0, width, height, false, true, false);

                      // and read them from there
                      rowIdA = aa_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      rowIdB = aa_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      tableId = aa_fbo->readTableIdBuffer(0, 0, width, height);
                    } else {
                      // read directly from the compositor FBO
                      rowIdA = compositor_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      rowIdB =
                          compositor_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      tableId = compositor_fbo->readTableIdBuffer(0, 0, width, height);
                    }
                  }

                  rtn.addAccumulationRenderPass(passCnt,
                                                width,
                                                height,
                                                txWidth,
                                                txHeight,
                                                txDepth,
                                                textureArrayData,
                                                rowIdA,
                                                rowIdB,
                                                tableId);
                } else {
                  if (compositor_fbo->getNumSamples() > 1) {
                    //
                    // AA on
                    //

                    // get IDs
                    if (doHitTest) {
                      // BLIT the single-sample IDs to the AA FBO
                      compositor_fbo->blitToFramebuffer(
                          *aa_fbo, 0, 0, width, height, false, true, false);

                      // then read them
                      rowIdA = aa_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      rowIdB = aa_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      tableId = aa_fbo->readTableIdBuffer(0, 0, width, height);
                    }

                    // get color
                    auto pixels = getConcatenatedColorSampleBuffers(
                        *qrmItr, *compositor_fbo, width, height);

                    // add pass
                    rtn.addColorRenderPass(passCnt,
                                           width,
                                           height,
                                           4,
                                           compositor_fbo->getNumSamples(),
                                           pixels,
                                           rowIdA,
                                           rowIdB,
                                           tableId);
                  } else {
                    //
                    // AA off
                    //

                    // get IDs
                    if (doHitTest) {
                      rowIdA = compositor_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      rowIdB =
                          compositor_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      tableId = compositor_fbo->readTableIdBuffer(0, 0, width, height);
                    }

                    // get color
                    auto pixels = compositor_fbo->readColorBuffer(0, 0, width, height);

                    // add pass
                    rtn.addColorRenderPass(
                        passCnt, width, height, 4, 1, pixels, rowIdA, rowIdB, tableId);
                  }
                }
                deviceContext.setClearColor(0, 0, 0, 0);
                deviceContext.clearAll();
              }
            });

        if (final_id_fbo->getNumSamples() > 1) {
          if (_ctx->doHitTest()) {
            // only need to blit the id buffers
            const auto& deviceContext = final_id_fbo->getDeviceContext();
            ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&deviceContext, false);
            final_id_fbo->blitToFramebuffer(
                *aa_fbo, 0, 0, _ctx->getWidth(), _ctx->getHeight(), false, true, false);
          }
          final_id_fbo = aa_fbo;
        }

        CHECK(final_id_fbo->getNumSamples() == 1);
      }

      if (final_id_fbo && _ctx->doHitTest()) {
        const auto& deviceContext = final_id_fbo->getDeviceContext();
        CHECK(_id1APixels && _id2Pixels && _pbo1A && _pbo2 &&
              deviceContext.getGpuId() == _pboGpu);
        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&deviceContext, false);

        final_id_fbo->copyRowIdBufferToPbo(_pbo1A, true);
        if (_id1BPixels && _pbo1B) {
          final_id_fbo->copyRowIdBufferToPbo(_pbo1B, false);
        }
        final_id_fbo->copyTableIdBufferToPbo(_pbo2);
      }

      _idPixelsDirty = true;
    }
    return rtn;
  } catch (const ::GfxDriver::OutOfGpuMemoryError& e) {
    _clearAll();
    throw e;
  } catch (const ::GfxDriver::RenderError& e) {
    _clearAll(true);
    throw e;
  } catch (const std::exception& e) {
    _clearAll(true);
    throw std::runtime_error(e.what());
  }
}

PngData QueryRenderer::renderToPng(int compressionLevel) {
  RUNTIME_EX_ASSERT(compressionLevel >= -1 && compressionLevel <= 9,
                    "QueryRenderer " + std::string(_ctx->getRenderSession()) +
                        ": Invalid compression level " +
                        std::to_string(compressionLevel) + ". It must be a " +
                        "value between 0 (no zlib compression) to 9 (most zlib "
                        "compression), or -1 (use default).");

  auto usedGpus = _ctx->getUsedGpus();
  {
    START_RENDERER_TIMER(render_timer);
    _render(usedGpus, false);
    STOP_RENDERER_TIMER(render_timer, nullptr, INFO, "render");
  }

  try {
    START_RENDERER_TIMER(png_timer);

    int width = _ctx->getWidth();
    int height = _ctx->getHeight();
    std::shared_ptr<unsigned char> pixelsPtr = nullptr;

    // TODO(scb): should we ever be able to even get here if numGpus < 1?
    int numGpus = usedGpus.size();
    if (numGpus) {
      auto& qrmGpuCache = _ctx->getRootGpuCache();
      auto& qrmPerGpuData = qrmGpuCache.getRootPerGpuData();
      auto itr = qrmPerGpuData.find(*usedGpus.begin());
      CHECK(itr != qrmPerGpuData.end());

      if (numGpus > 1) {
        auto compId = qrmGpuCache.getCompositorGpuId();
        if (compId != (*itr)->getGpuId()) {
          itr = qrmPerGpuData.find(compId);
          CHECK(itr != qrmPerGpuData.end());
        }

        auto compositor_ptr = qrmGpuCache.getCompositorPtr();
        CHECK(compositor_ptr);

        const auto& deviceContext = compositor_ptr->getDeviceContext();
        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&deviceContext, true);

        auto framebufferPtr = (*itr)->getAntiAliasingFramebuffer();
        if (framebufferPtr) {
          framebufferPtr->bind();
          pixelsPtr = framebufferPtr->readColorBuffer(0, 0, width, height);
        } else {
          pixelsPtr = compositor_ptr->readColorBuffer(0, 0, width, height);
        }
      } else {
        const auto& deviceContext = (*itr)->getDeviceContext();
        auto framebufferPtr = (*itr)->getAntiAliasingFramebuffer();
        if (!framebufferPtr) {
          framebufferPtr = (*itr)->getRenderFramebuffer();
        }

        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&deviceContext, true);

        framebufferPtr->bind();
        pixelsPtr = framebufferPtr->readColorBuffer(0, 0, width, height);
      }
    } else if (width > 0 && height > 0) {
      pixelsPtr.reset(new unsigned char[width * height * 4],
                      std::default_delete<unsigned char[]>());
      std::memset(pixelsPtr.get(), 0, width * height * 4 * sizeof(unsigned char));

      if (_ctx->doHitTest()) {
        // clear out the id buffer
        _id1APixels->resetToDefault();
        if (_id1BPixels) {
          _id1BPixels->resetToDefault();
        }
        _id2Pixels->resetToDefault();
      }
    }

    auto r = PngData(width, height, pixelsPtr, compressionLevel);

    STOP_RENDERER_TIMER(png_timer, nullptr, INFO, "makepng");

    return r;
  } catch (const ::GfxDriver::OutOfGpuMemoryError& e) {
    _clearAll();
    throw e;
  } catch (const ::GfxDriver::RenderError& e) {
    _clearAll(true);
    throw e;
  } catch (const std::exception& e) {
    _clearAll(true);
    throw std::runtime_error(e.what());
  }
}

PngData QueryRenderer::compositeRenderDataToPng(const std::vector<RawRenderData>& buffers,
                                                int compressionLevel) {
  RUNTIME_EX_ASSERT(compressionLevel >= -1 && compressionLevel <= 9,
                    "QueryRenderer " + std::string(_ctx->getRenderSession()) +
                        ": Invalid compression level " +
                        std::to_string(compressionLevel) + ". It must be a " +
                        "value between 0 (no zlib compression) to 9 (most zlib "
                        "compression), or -1 (use default).");

  try {
    // update everything marked dirty before rendering
    _update();

    std::shared_ptr<unsigned char> pixelsPtr = nullptr;
    auto& qrmGpuCache = _ctx->getRootGpuCache();
    auto& distCompositor = qrmGpuCache.getDistributedCompositor(_ctx->getShaderManager());
    const auto& deviceContext = distCompositor.getDeviceContext();

    size_t width = _ctx->getWidth();
    size_t height = _ctx->getHeight();
    if (buffers.size()) {
      width = buffers[0].width;
      height = buffers[0].height;
    }

    // determine max number of pixel samples in the buffers
    // and validate that all buffers with pixel data (those
    // where numPixelChannels > 0) have the same numPixelSamples
    int max_num_pixel_samples = 0;
    int last_num_pixel_samples = -1;
    for (const auto& buffer : buffers) {
      for (const auto& passData : buffer.passData) {
        const auto& this_num_pixel_channels = passData.second.numPixelChannels;
        if (this_num_pixel_channels > 0) {
          const auto& this_num_pixel_samples = passData.second.numPixelSamples;
          max_num_pixel_samples = std::max(max_num_pixel_samples, this_num_pixel_samples);
          if (last_num_pixel_samples < 0) {
            last_num_pixel_samples = this_num_pixel_samples;
          } else {
            CHECK_EQ(this_num_pixel_samples, last_num_pixel_samples);
          }
        }
      }
    }

    setWidthHeight(width, height);
    if (_ctx->doHitTest() && (!_pbo1A || !_pbo1B || !_pbo2)) {
      _createPbo({deviceContext.getGpuId()}, width, height);
    }

    if (width > 0 && height > 0) {
      if (buffers.size()) {
        auto& qrmPerGpuData = qrmGpuCache.getRootPerGpuData();
        auto qrmItr = qrmPerGpuData.find(deviceContext.getGpuId());
        CHECK(qrmItr != qrmPerGpuData.end());

        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
            &deviceContext,
            false);  // TODO(scb): deactivate?

        // get the FBO the compositor is rendering into
        auto fbo = distCompositor.getFramebufferPtr();
        CHECK(fbo);
        CHECK(fbo->getNumSamples() == 1 || fbo->getNumSamples() == 4);

        // render the image
        distCompositor.render(*_ctx, buffers);

        // do final SMAA and BLIT to single-sample target
        auto aaFbo = _runAntialiasingPass(*qrmItr, *fbo);
        if (fbo->getNumSamples() > 1) {
          fbo = aaFbo;
        }

        // fetch IDs
        if (_ctx->doHitTest()) {
          // copy row/table id data over to the pbos for lazy device->host transfer
          CHECK(_id1APixels && _id2Pixels && _pbo1A && _pbo2 &&
                deviceContext.getGpuId() == _pboGpu);
          fbo->copyRowIdBufferToPbo(_pbo1A, true);
          if (_id1BPixels && _pbo1B) {
            fbo->copyRowIdBufferToPbo(_pbo1B, false);
          }
          fbo->copyTableIdBufferToPbo(_pbo2);
        }

        // now fetch the color buffer
        pixelsPtr = fbo->readColorBuffer(0, 0, width, height);

        // mark the host row id/table id caches as dirty
        _idPixelsDirty = true;
      } else {
        pixelsPtr.reset(new unsigned char[width * height * 4],
                        std::default_delete<unsigned char[]>());
        std::memset(pixelsPtr.get(), 0, width * height * 4 * sizeof(unsigned char));
        if (_ctx->doHitTest()) {
          // clear out the id buffer
          _id1APixels->resetToDefault();
          if (_id1BPixels) {
            _id1BPixels->resetToDefault();
          }
          _id2Pixels->resetToDefault();
        }
      }
    }

    return PngData(width, height, pixelsPtr, compressionLevel);
  } catch (const ::GfxDriver::OutOfGpuMemoryError& e) {
    _clearAll();
    throw e;
  } catch (const ::GfxDriver::RenderError& e) {
    _clearAll(true);
    throw e;
  } catch (const std::exception& e) {
    _clearAll(true);
    throw std::runtime_error(e.what());
  }
}

bool QueryRenderer::_updateIdBuffers() {
  if (_id1APixels && _id2Pixels) {
    if (_idPixelsDirty) {
      size_t width = _ctx->getWidth();
      size_t height = _ctx->getHeight();
      CHECK(_id1APixels->getWidth() == width && _id1APixels->getHeight() == height &&
            _id2Pixels->getWidth() == width && _id2Pixels->getHeight() == height);

      unsigned int* rawIds1A = _id1APixels->getDataPtr();
      int* rawIds2 = _id2Pixels->getDataPtr();

      auto& qrmPerGpuData = _ctx->getRootGpuCache().getRootPerGpuData();
      auto itr = qrmPerGpuData.find(_pboGpu);

      if (itr != qrmPerGpuData.end()) {
        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&(*itr)->getDeviceContext(),
                                                           true);
        _pbo1A->readIdBuffer(width, height, rawIds1A);
        if (_id1BPixels && _pbo1B) {
          auto rawIds1B = _id1BPixels->getDataPtr();
          _pbo1B->readIdBuffer(width, height, rawIds1B);
        }
        _pbo2->readIdBuffer(width, height, rawIds2);
        _releasePbo();
      }

      _idPixelsDirty = false;
    }
    return true;
  }
  return false;
}

HitInfo QueryRenderer::getIdAt(size_t x, size_t y, size_t pixelRadius) {
  RUNTIME_EX_ASSERT(_ctx->doHitTest(),
                    "QueryRenderer " + std::string(_ctx->getRenderSession()) +
                        " was not initialized for hit-testing.");

  try {
    uint64_t id = 0;
    int tableId = 0;

    if (_id1APixels && _id2Pixels) {
      size_t width = _ctx->getWidth();
      size_t height = _ctx->getHeight();
      if (x < width && y < height) {
        // make sure we have fully updated our cached ids first before accessing
        _updateIdBuffers();

        if (pixelRadius == 0) {
          id = static_cast<uint64_t>(_id1APixels->get(x, y));
          if (_id1BPixels) {
            id |= (static_cast<uint64_t>(_id1BPixels->get(x, y)) << 32);
          }
          tableId = _id2Pixels->get(x, y);
        } else {
          using KernelMap = std::unordered_map<size_t, Array2df>;
          static KernelMap gaussKernels;

          size_t pixelRadius2xPlus1 = pixelRadius * 2 + 1;
          auto itr = gaussKernels.find(pixelRadius);
          if (itr == gaussKernels.end()) {
            itr = gaussKernels.insert(
                itr,
                std::make_pair(pixelRadius,
                               createGaussianKernel(pixelRadius2xPlus1, 0.75)));
          }

          const Array2df& kernel = itr->second;
          Array2dui ids1A(pixelRadius2xPlus1, pixelRadius2xPlus1);
          Array2dui ids1B(pixelRadius2xPlus1, pixelRadius2xPlus1);
          Array2di ids2(pixelRadius2xPlus1, pixelRadius2xPlus1);

          ids1A.copyFromPixelCenter(*_id1APixels,
                                    x,
                                    y,
                                    pixelRadius,
                                    pixelRadius,
                                    pixelRadius,
                                    pixelRadius,
                                    ::GfxDriver::Objects::WrapType::USE_DEFAULT);

          if (_id1BPixels) {
            ids1B.copyFromPixelCenter(*_id1BPixels,
                                      x,
                                      y,
                                      pixelRadius,
                                      pixelRadius,
                                      pixelRadius,
                                      pixelRadius,
                                      ::GfxDriver::Objects::WrapType::USE_DEFAULT);
          }

          ids2.copyFromPixelCenter(*_id2Pixels,
                                   x,
                                   y,
                                   pixelRadius,
                                   pixelRadius,
                                   pixelRadius,
                                   pixelRadius,
                                   ::GfxDriver::Objects::WrapType::USE_DEFAULT);

          // build up the counter
          std::unordered_map<unsigned int, std::unordered_map<uint64_t, float>>
              idCounterMap;
          decltype(idCounterMap)::iterator tableIdItr;
          std::unordered_map<uint64_t, float>::iterator idItr;
          for (size_t i = 0; i < pixelRadius2xPlus1; ++i) {
            for (size_t j = 0; j < pixelRadius2xPlus1; ++j) {
              id = static_cast<uint64_t>(ids1A[i][j]);
              id |= (static_cast<uint64_t>(ids1B[i][j]) << 32);
              tableId = ids2[i][j];

              // TODO(croot): what about cases where there's no table id defined?
              if (id > 0 &&
                  kernel[i][j] >
                      0) {  // don't include empty pixels or gaussian distro outliers
                if ((tableIdItr = idCounterMap.find(tableId)) == idCounterMap.end()) {
                  tableIdItr = idCounterMap.insert(
                      tableIdItr,
                      std::make_pair(tableId,
                                     std::unordered_map<uint64_t, float>({{id, 0.0}})));
                }

                if ((idItr = tableIdItr->second.find(id)) == tableIdItr->second.end()) {
                  idItr = tableIdItr->second.insert(idItr, std::make_pair(id, 0.0));
                }
                idItr->second += kernel[i][j];
              }
            }
          }

          if (idCounterMap.size() == 0) {
            id = 0;
            tableId = 0;
          } else if (idCounterMap.size() == 1) {
            tableIdItr = idCounterMap.begin();
            if (tableIdItr->second.size() == 1) {
              id = tableIdItr->second.begin()->first;
            } else {
              idItr = std::max_element(
                  tableIdItr->second.begin(), tableIdItr->second.end(), idCounterCompare);
              id = idItr->first;
            }
            tableId = tableIdItr->first;
          } else {
            std::vector<std::tuple<unsigned int, uint64_t, float>> flattened(
                idCounterMap.size());

            size_t idx = 0;
            std::for_each(
                idCounterMap.begin(), idCounterMap.end(), [&flattened, &idx](auto& item) {
                  auto itr = std::max_element(
                      item.second.begin(), item.second.end(), idCounterCompare);
                  flattened[idx++] = std::make_tuple(item.first, itr->first, itr->second);
                });

            auto itr = std::max_element(
                flattened.begin(), flattened.end(), [](auto& item, auto& item2) {
                  return std::get<2>(item) < std::get<2>(item2);
                });
            id = std::get<1>(*itr);
            tableId = std::get<0>(*itr);
          }
        }
      }
    }

    auto rtnTableId = static_cast<TableId>((std::abs(tableId) >> 17) *
                                           (std::signbit(tableId) ? -1 : 1));
    auto dataId = static_cast<uint8_t>((std::abs(tableId) >> 12) & 31);
    auto nodeIdx = static_cast<int16_t>(std::abs(tableId) & 4095);
    return HitInfo(rtnTableId, id, dataId, nodeIdx);
  } catch (const ::GfxDriver::OutOfGpuMemoryError& e) {
    _clearAll();
    throw e;
  } catch (const ::GfxDriver::RenderError& e) {
    _clearAll(true);
    throw e;
  } catch (const std::exception& e) {
    _clearAll(true);
    throw std::runtime_error(e.what());
  }
}

std::string QueryRenderer::getVegaTableNameFromIndex(const int8_t dataId) const {
  if (dataId < 0 || static_cast<size_t>(dataId) >= _ctx->_dataTableMap.size()) {
    return "";
  }

  return _ctx->_dataTableMap[dataId]->getName();
}

QueryDataTableBaseType QueryRenderer::getVegaTableTypeWithTableId(
    const TableId tableId) const {
  RUNTIME_EX_ASSERT(tableId != QueryResultCache::emptyTableId,
                    "TableId " + std::to_string(tableId) + " is not a valid table id.");

  // TODO(croot): improve the performance here with a different data structure
  // for the data objects that is query-able by table id?
  // I don't expect the number of tables in a vega to be very many, so just iterating
  // over them all shouldn't be a big deal for now.
  QueryDataTableBaseType baseType = QueryDataTableBaseType::UNSUPPORTED;
  std::for_each(
      _ctx->_dataTableMap.begin(),
      _ctx->_dataTableMap.end(),
      [&](const auto& dataTablePtr) {
        auto sqlTablePtr = std::dynamic_pointer_cast<BaseQueryDataTableSQL>(dataTablePtr);
        if (sqlTablePtr && sqlTablePtr->getPrimaryTableId() == tableId) {
          auto baseTablePtr = std::dynamic_pointer_cast<BaseQueryDataTable>(dataTablePtr);
          CHECK(baseTablePtr);
          if (baseType == QueryDataTableBaseType::UNSUPPORTED) {
            baseType = baseTablePtr->getBaseType();
          } else {
            RUNTIME_EX_ASSERT(baseTablePtr->getBaseType() == baseType,
                              std::string(_ctx->getRenderSession()) +
                                  ": There is more than 1 table in the vega with the "
                                  "same table id, but the tables have "
                                  "differing table types. Cannot distinguish the table "
                                  "type for table id " +
                                  std::to_string(tableId));
          }
        }
      });

  RUNTIME_EX_ASSERT(baseType != QueryDataTableBaseType::UNSUPPORTED,
                    std::string(_ctx->getRenderSession()) + ": The table id " +
                        std::to_string(tableId) +
                        " is not used by any of the vega tables.");

  return baseType;
}

size_t QueryRenderer::getNumTotalMarks() const {
  return _ctx->getNumTotalMarks();
}

size_t QueryRenderer::getNumAggRenderableMarks() const {
  return _ctx->getNumAggRenderableMarks();
}

size_t QueryRenderer::getNumSoloAggRenderableMarks() const {
  return _ctx->getNumSoloAggRenderableMarks();
}

void QueryRenderer::applyProjectionTransforms() const {
  // TODO(adb): for now, we will just apply a transform to each data table for each mark.
  // In the future, we will need to be smarter about not applying the same transform
  // twice. In the distant future, we will also need to be smarter about dealing with the
  // case where two marks with different projections reference the same data (not allowed,
  // for now)

  for (auto const& mark : _ctx->_markConfigs) {
    if (mark->hasProjection()) {
      const auto data_ptr = mark->getDataPtr();
      CHECK(data_ptr);
      const auto proj_ptr = mark->getProjection();
      CHECK(proj_ptr);
// TODO(adb): support spatial projections w/ cuda. We error out here because we can easily
// catch the exception and gracefully stop the Render request.
#ifdef HAVE_CUDA
      proj_ptr->applyProjectionTransformToData(
          data_ptr, _ctx->getCudaMgr(), _ctx->getRootGpuCache(), mark->getCoordProps());
#else
      THROW_RUNTIME_EX(
          "Spatial projection currently not supported in CUDA-disabled builds.");
#endif  // HAVE_CUDA
    }
  }
}

AggDataMap QueryRenderer::getAggDataMapAndClearOpp() const {
  return _ctx->getAggDataMapAndClearOpp();
}

void QueryRenderer::setAggDataMap(const AggDataMap& mergedData) {
  _ctx->setAggDataMap(mergedData,
                      QueryRendererContext::DistribDataAggMode::POST_AGGREGATION);
}

std::string QueryRenderer::getVegaMetaData() const {
  return _ctx->getVegaMetaData();
}

}  // namespace QueryRenderer
