#include "VegaParser.h"
#include "QueryRendererContext.h"

#include "Data/QueryDataTable.h"
#include "Data/Utils.h"
#include "Marks/BaseMark.h"
#include "Marks/Utils.h"
#include "Projections/Projection.h"
#include "Projections/Utils.h"
#include "Scales/ScaleFactory.h"

#include <rapidjson/error/en.h>
#include "Utils/RapidJSONUtils.h"

#include <GfxDriver/RenderError.h>
#include <GfxDriver/ShaderCompiler/SpirvArtifacts.h>
#include <GfxDriver/ShaderCompiler/Types.h>

namespace QueryRenderer {

namespace JSONSchema_v1 {
constexpr char kMetaProp[] = "usermeta";
constexpr char kShortNameProp[] = "shortName";
constexpr char kShaderArtifactsProp[] = "shaderArtifacts";
constexpr char kDataProp[] = "data";
constexpr char kProjProp[] = "projections";
constexpr char kScaleProp[] = "scales";
constexpr char kMarkProp[] = "marks";
constexpr char kWidthProp[] = "width";
constexpr char kHeightProp[] = "height";
}  // namespace JSONSchema_v1

VegaParser::VegaParser(QueryRendererContext& ctx) : ctx_(ctx) {}

void VegaParser::parse(const std::string& configJSON, bool forceUpdate) {
  auto jsonDocumentPtr = std::make_unique<rapidjson::Document>();

  jsonDocumentPtr->Parse(configJSON.c_str());

  // TODO(croot): this can be removed if the executor will handle the initial parse.
  RUNTIME_EX_ASSERT(
      !jsonDocumentPtr->HasParseError(),
      RapidJSONUtils::createJsonParseError(
          JSONLocation(ctx_.getRenderSession(), nullptr, rapidjson::Pointer()),
          "json offset: " + std::to_string(jsonDocumentPtr->GetErrorOffset()) +
              ", error: " +
              rapidjson::GetParseError_En(jsonDocumentPtr->GetParseError())));

  JSONLocation root_loc(
      ctx_.getRenderSession(), jsonDocumentPtr.get(), rapidjson::Pointer());

  if (forceUpdate) {
    ctx_.clear_(false);
  }

  // Check if the json cache is either empty or not equivalent to jsonDocumentPtr
  // Also check if a data table member invalidates the json (jsonNeedsUpdating)
  if (!ctx_.jsonCache_ || *ctx_.jsonCache_ != *jsonDocumentPtr ||
      ctx_.jsonNeedsUpdating()) {
    RUNTIME_EX_ASSERT(root_loc.isObject(),
                      RapidJSONUtils::createJsonParseError(
                          root_loc, "Root object is not a JSON object."));

    //
    // Render dimensions
    //
    {
      const auto width_loc =
          root_loc.getMember(JSONSchema_v1::kWidthProp, JSONValueType::kUInt, true);
      size_t width = width_loc.getUint();

      const auto height_loc =
          root_loc.getMember(JSONSchema_v1::kHeightProp, JSONValueType::kUInt, true);
      size_t height = height_loc.getUint();

      // setWidthHeight(width, height);
      ctx_.setWidthHeight_(width, height);
    }

    //
    // Metadata
    //
    {
      const auto meta_loc =
          root_loc.getMember(JSONSchema_v1::kMetaProp, JSONValueType::kObject, false);

      if (meta_loc.isValid()) {
        auto metadata = std::make_unique<VegaMetaData>();

        const auto shortname_loc = meta_loc.getMember(
            JSONSchema_v1::kShortNameProp, JSONValueType::kString, false);
        if (shortname_loc.isValid()) {
          metadata->shortName = meta_loc[JSONSchema_v1::kShortNameProp].getString();
        }
        const auto artifacts = meta_loc.getMember(
            JSONSchema_v1::kShaderArtifactsProp, JSONValueType::kArray, false);
        if (artifacts.isValid()) {
          int bits = GfxDriver::ShaderArtifactTypeBits::kNone;
          for (size_t i = 0; i < artifacts.size(); ++i) {
            bits |= GfxDriver::string_to_shader_artifact_type(
                artifacts.getArrayMember(i, JSONValueType::kString).getString());
          }
          metadata->shaderArtifactsToSave =
              static_cast<GfxDriver::ShaderArtifactTypeBits>(bits);
        }

        ctx_.vegaMetaData_ = std::move(metadata);
      }
    }
    //
    // Data table (DataRef in context)
    //
    std::array<std::vector<QueryDataTableJSONShPtr>,
               static_cast<size_t>(RefEventType::ALL)>
        dataEvents;
    {
      auto data_loc =
          root_loc.getMember(JSONSchema_v1::kDataProp, JSONValueType::kArray, false);
      if (data_loc.isValid()) {
        std::unordered_set<std::string> visitedNames;
        std::unordered_set<std::string> unvisitedNames;
        std::unordered_set<std::string> sourcedNames;
        unvisitedNames.reserve(ctx_.dataTableMap_.size());
        for (auto kv : ctx_.dataTableMap_) {
          unvisitedNames.insert(kv->getNameRef());
        }

        auto buildDataTable = [this, &dataEvents, &unvisitedNames, &visitedNames](
                                  const JSONLocation& json_loc,
                                  const std::string& tableName,
                                  const QueryDataTableBaseType baseDataType,
                                  const QueryDataTableType dataType) {
          auto dataTablePtr = ctx_.getDataTable(tableName);
          if (!dataTablePtr) {
            dataTablePtr = createDataTable(json_loc, ctx_, tableName);
            auto dtPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataTablePtr);
            CHECK(dtPtr);
            ctx_.dataTableMap_.push_back(dtPtr);
          } else {
            // TODO(croot): data table is changing. Need to validate any previously
            // existing references. One way to do this is store a map of all objects
            // changing in-place in order to validate.
            if (dataTablePtr->getBaseType() != baseDataType ||
                dataTablePtr->getType() != dataType) {
              // completely new data table type, so destroy previous one and
              // build a new one from scratch.
              auto& nameLookup =
                  ctx_.dataTableMap_.get<QueryRendererContext::DataTableName>();
              auto itr = nameLookup.find(tableName);
              CHECK(itr != nameLookup.end());
              dataTablePtr = createDataTable(json_loc, ctx_, tableName);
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
        auto& nameLookup = ctx_.dataTableMap_.get<QueryRendererContext::DataTableName>();
        for (const auto& itr : unvisitedNames) {
          auto dataPtr = ctx_.getDataTable(itr);
          dataPtr->_markForDeletion();
          auto dataTableJSONPtr =
              std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataPtr);
          CHECK(dataTableJSONPtr);
          dataEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(
              dataTableJSONPtr);
          nameLookup.erase(itr);
        }
      } else {
        for (auto kv : ctx_.dataTableMap_) {
          auto dataPtr = ctx_.getDataTable(kv->getNameRef());
          dataPtr->_markForDeletion();
          auto dataTableJSONPtr =
              std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataPtr);
          CHECK(dataTableJSONPtr);
          dataEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(
              dataTableJSONPtr);
        }
        ctx_.dataTableMap_.clear();
      }
    }

    //
    // Projections
    //
    std::array<std::vector<ProjectionShPtr>, static_cast<size_t>(RefEventType::ALL)>
        projectionEvents;
    {
      auto proj_loc =
          root_loc.getMember(JSONSchema_v1::kProjProp, JSONValueType::kArray, false);
      if (proj_loc.isValid()) {
        ProjectionShPtr projPtr;
        std::unordered_set<std::string> visitedNames;
        std::unordered_set<std::string> unvisitedNames;
        unvisitedNames.reserve(ctx_.projectionConfigMap_.size());
        for (const auto& kv : ctx_.projectionConfigMap_) {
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

          projPtr = ctx_.getProjection(projectionName);
          if (!projPtr) {
            projPtr = createProjection(proj_item_loc, ctx_, projectionName);
            ctx_.projectionConfigMap_.push_back(projPtr);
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
            ctx_.projectionConfigMap_.get<QueryRendererContext::ProjectionName>();
        for (const auto& unvisitedName : unvisitedNames) {
          projPtr = ctx_.getProjection(unvisitedName);
          projNameLookup.erase(unvisitedName);
          projectionEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(projPtr);
        }

      } else {
        for (const auto& kv : ctx_.projectionConfigMap_) {
          const auto projPtr = ctx_.getProjection(kv->getNameRef());
          projectionEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(projPtr);
        }
        ctx_.projectionConfigMap_.clear();
      }
    }

    //
    // Scales
    //
    std::array<std::vector<ScaleShPtr>, static_cast<size_t>(RefEventType::ALL)>
        scaleEvents;
    {
      auto scale_loc =
          root_loc.getMember(JSONSchema_v1::kScaleProp, JSONValueType::kArray, false);
      if (scale_loc.isValid()) {
        ScaleShPtr scalePtr;
        std::unordered_set<std::string> visitedNames;
        std::unordered_set<std::string> unvisitedNames;
        unvisitedNames.reserve(ctx_.scaleConfigMap_.size());
        for (auto& kv : ctx_.scaleConfigMap_) {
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

          scalePtr = ctx_.getScale(scaleName);

          if (!scalePtr) {
            scalePtr = createScale(scale_item_loc, ctx_, scaleName);
            CHECK(scalePtr);
            ctx_.scaleConfigMap_.push_back(scalePtr);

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
                        scale_item_loc, ctx_, currScaleType) ||
                (rangeDataType = scalePtr->getRangeDataType()) !=
                    getScaleRangeDataTypeFromJSONObj(
                        scale_item_loc, ctx_, currScaleType) ||
                (rangeDataType == QueryDataType::COLOR &&
                 getScaleRangeColorTypeFromJSONObj(scale_item_loc).first !=
                     scalePtr->getRangeColorType())) {
              // completely new scale type, so destroy previous one and
              // build a new one from scratch.

              auto& nameLookup =
                  ctx_.scaleConfigMap_.get<QueryRendererContext::ScaleName>();
              auto itr = nameLookup.find(scaleName);
              CHECK(itr != nameLookup.end());
              auto prevScalePtr = *itr;
              scalePtr = createScale(scale_item_loc, ctx_, scaleName);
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
            ctx_.scaleConfigMap_.get<QueryRendererContext::ScaleName>();
        for (const auto& unvisitedName : unvisitedNames) {
          scalePtr = ctx_.getScale(unvisitedName);
          scalePtr->markForDeletion();
          scaleNameLookup.erase(unvisitedName);
          ctx_.accumulatorScales_.erase(unvisitedName);
          scaleEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(scalePtr);
        }

      } else {
        for (auto& kv : ctx_.scaleConfigMap_) {
          const auto scalePtr = ctx_.getScale(kv->getNameRef());
          scalePtr->markForDeletion();
          ctx_.accumulatorScales_.erase(kv->getNameRef());
          scaleEvents[static_cast<size_t>(RefEventType::REMOVE)].push_back(scalePtr);
        }
        ctx_.scaleConfigMap_.clear();
      }
    }

    //
    // Marks
    //
    {
      auto mark_loc =
          root_loc.getMember(JSONSchema_v1::kMarkProp, JSONValueType::kArray, false);
      if (mark_loc.isValid()) {
        size_t i;
        for (i = 0; i < mark_loc.size(); ++i) {
          const auto mark_item_loc = mark_loc[i];
          if (i == ctx_.markConfigs_.size()) {
            ctx_.markConfigs_.emplace_back(createMark(mark_item_loc, ctx_));
          } else {
            // do an update
            if (ctx_.markConfigs_[i]->getType() !=
                getMarkTypeFromJSONObj(mark_item_loc)) {
              ctx_.markConfigs_[i] = createMark(mark_item_loc, ctx_);
            } else {
              ctx_.markConfigs_[i]->updateFromJSONObj(mark_item_loc);
            }
          }
        }

        if (i < ctx_.markConfigs_.size()) {
          ctx_.markConfigs_.resize(i);
        }
      } else {
        ctx_.markConfigs_.clear();
      }
    }

    // setting ownership of the json document to the ctx.
    // NOTE: jsonDocumentPtr should not be used after this point
    ctx_.jsonCache_ = std::move(jsonDocumentPtr);

    // now fire events so dependencies are cleaned and validated
    for (size_t i = 0; i < dataEvents.size(); ++i) {
      for (auto& dataPtr : dataEvents[i]) {
        ctx_.fireRefEvent(static_cast<RefEventType>(i), dataPtr);
      }
    }

    for (size_t i = 0; i < projectionEvents.size(); ++i) {
      for (auto& projectionPtr : projectionEvents[i]) {
        ctx_.fireRefEvent(static_cast<RefEventType>(i), projectionPtr);
      }
    }

    for (size_t i = 0; i < scaleEvents.size(); ++i) {
      for (auto& scalePtr : scaleEvents[i]) {
        ctx_.fireRefEvent(static_cast<RefEventType>(i), scalePtr);
      }
    }

    // validate the render order after all updates
    std::unordered_set<std::string> visitedAccumulators;
    std::string activeAccumulator, currAccumulator;

    for (size_t i = 0; i < ctx_.markConfigs_.size(); ++i) {
      if (ctx_.markConfigs_[i]->hasAccumulator()) {
        currAccumulator = ctx_.markConfigs_[i]->getAccumulatorScaleName();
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
}

}  // namespace QueryRenderer
