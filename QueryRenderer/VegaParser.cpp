#include "QueryRenderer/VegaParser.h"

#include <rapidjson/error/en.h>

#include "GfxDriver/RenderError.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/ShaderCompiler/SpirvArtifacts.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "QueryRenderer/Data/QueryDataTable.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "QueryRenderer/Projections/Utils.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Scales/Scale.h"
#include "QueryRenderer/Scales/ScaleAccumState.h"
#include "QueryRenderer/Scales/ScaleFactory.h"
#include "Utils/RapidJSONUtils.h"

namespace QueryRenderer {

namespace JSONSchema_v1 {
constexpr char kMetaProp[] = "usermeta";
constexpr char kShortNameProp[] = "shortName";
constexpr char kShaderArtifactsProp[] = "shaderArtifacts";
constexpr char kClearCachesProp[] = "clearCaches";
constexpr char kDataProp[] = "data";
constexpr char kProjProp[] = "projections";
constexpr char kScaleProp[] = "scales";
constexpr char kMarkProp[] = "marks";
constexpr char kWidthProp[] = "width";
constexpr char kHeightProp[] = "height";
constexpr char kViewRenderOptionsProp[] = "viewRenderOptions";
constexpr char kPremultipliedAlphaProp[] = "premultipliedAlpha";
}  // namespace JSONSchema_v1

VegaParser::VegaParser(QueryRendererContext& ctx) : ctx_(ctx) {}

void VegaParser::parse(const std::string& json_str) {
  RENDER_LOG_SCOPE();
  try {
    parseInternal(json_str);

    // now update the data
    ctx_.updateConfigGpuResources();

    // clean up any update/changed state flags
    ctx_.postJSONUpdate();
  } catch (...) {
    // Context will be partially initialized, so just clear its state completely
    ctx_.clear();
    std::rethrow_exception(std::current_exception());
  }
}

namespace {

/**
 * Internal struct for storing metadata for vega data elements. Metadata includes:
 *  - vega json location info
 *  - data element name
 *  - data element's input format (sql, embedded, etc.)
 *  - data element's output format (i.e. poly/line/other)
 */
struct DataElementInfo {
  explicit DataElementInfo(std::pair<DataInputFormat, DataOutputFormat> io_formats,
                           JSONLocation in_json_location)
      : json_location(std::move(in_json_location))
      , name(getDataTableNameFromJSONObj(json_location))
      , input_format(io_formats.first)
      , output_format(io_formats.second) {}

  explicit DataElementInfo(JSONLocation in_json_location)
      : DataElementInfo(getDataIOFormatsFromJSONObj(in_json_location),
                        std::move(in_json_location)) {}

  const JSONLocation json_location;
  const std::string name;
  DataInputFormat input_format;
  DataOutputFormat output_format;
};

}  // namespace

void VegaParser::parseInternal(const std::string& json_str) {
  auto json_document = std::make_unique<rapidjson::Document>();

  json_document->Parse(json_str.c_str());

  // TODO(croot): this can be removed if the executor will handle the initial parse.
  RUNTIME_EX_ASSERT(
      !json_document->HasParseError(),
      RapidJSONUtils::createJsonParseError(
          JSONLocation(ctx_.getRenderSessionKey(), nullptr, rapidjson::Pointer()),
          "json offset: " + std::to_string(json_document->GetErrorOffset()) +
              ", error: " + rapidjson::GetParseError_En(json_document->GetParseError())));

  JSONLocation root_loc(
      ctx_.getRenderSessionKey(), json_document.get(), rapidjson::Pointer());

  // Check if the json cache is either empty or not equivalent to json_document
  // Also check if a data table member invalidates the json (jsonNeedsUpdating)
  if (ctx_.jsonNeedsUpdating(root_loc)) {
    RUNTIME_EX_ASSERT(root_loc.isObject(),
                      RapidJSONUtils::createJsonParseError(
                          root_loc, "Root object is not a JSON object."));

    //
    // Metadata
    //
    // Parsing the metadata first in case we need to clear caches
    //
    {
      const auto meta_loc =
          root_loc.getMember(JSONSchema_v1::kMetaProp, JSONValueType::kObject, false);

      if (meta_loc.isValid()) {
        auto metadata = std::make_unique<VegaMetaData>();

        const auto shortname_loc = meta_loc.getMember(
            JSONSchema_v1::kShortNameProp, JSONValueType::kString, false);
        if (shortname_loc.isValid()) {
          metadata->short_name = meta_loc[JSONSchema_v1::kShortNameProp].getString();
          LOG(INFO) << "Vega name: " << metadata->short_name;
          RENDER_LOG() << "Vega name: " << metadata->short_name;
        }
        const auto artifacts = meta_loc.getMember(
            JSONSchema_v1::kShaderArtifactsProp, JSONValueType::kArray, false);
        if (artifacts.isValid()) {
          int bits = gfx::ShaderArtifactTypeBits::kNone;
          for (size_t i = 0; i < artifacts.size(); ++i) {
            bits |= gfx::string_to_shader_artifact_type(
                artifacts.getArrayMember(i, JSONValueType::kString).getString());
          }
          metadata->shader_artifacts_to_save =
              static_cast<gfx::ShaderArtifactTypeBits>(bits);
        }

        const auto clear_caches_json = meta_loc.getMember(
            JSONSchema_v1::kClearCachesProp, JSONValueType::kBool, false);
        if (clear_caches_json.isValid()) {
          metadata->clear_caches = clear_caches_json.getBool();
        }

        if (metadata->clear_caches) {
          ctx_.clear();
        }

        ctx_.vega_meta_data_ = std::move(metadata);
      } else {
        ctx_.vega_meta_data_ = nullptr;
      }
    }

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

      ctx_.setWidthHeight(width, height);
    }

    //
    // View Render options
    //
    {
      ViewRenderOptions vro;
      const auto view_render_opts_loc = root_loc.getMember(
          JSONSchema_v1::kViewRenderOptionsProp, JSONValueType::kObject, false);

      if (view_render_opts_loc.isValid()) {
        const auto premultiplied_alpha_loc = view_render_opts_loc.getMember(
            JSONSchema_v1::kPremultipliedAlphaProp, JSONValueType::kBool, false);

        if (premultiplied_alpha_loc.isValid()) {
          vro.premultiplied_alpha = premultiplied_alpha_loc.getBool();
        }
      }
      ctx_.setViewRenderOptions(vro);
    }

    //
    // Data table (DataRef in context)
    //
    std::array<std::vector<QueryDataTableJSONShPtr>,
               static_cast<size_t>(RefEventType::kAll)>
        data_events;
    {
      auto data_loc =
          root_loc.getMember(JSONSchema_v1::kDataProp, JSONValueType::kArray, false);
      if (data_loc.isValid()) {
        std::unordered_set<std::string> visited_names;
        std::unordered_set<std::string> unvisited_names;
        std::unordered_set<std::string> sourced_names;
        unvisited_names.reserve(ctx_.data_table_map_.size());
        for (auto kv : ctx_.data_table_map_) {
          unvisited_names.insert(kv->getNameRef());
        }

        auto build_data_table = [this, &data_events, &unvisited_names, &visited_names](
                                    const DataElementInfo& data_element,
                                    const bool force) {
          auto data_table = ctx_.getDataTable(data_element.name);
          if (!data_table) {
            data_table =
                createDataTable(data_element.json_location, ctx_, data_element.name);
            auto data_table_json =
                std::dynamic_pointer_cast<BaseQueryDataTableJSON>(data_table);
            CHECK(data_table_json);
            ctx_.data_table_map_.push_back(data_table_json);
          } else {
            // TODO(croot): data table is changing. Need to validate any previously
            // existing references. One way to do this is store a map of all objects
            // changing in-place in order to validate.
            if (data_table->getOutputFormat() != data_element.output_format ||
                data_table->getInputFormat() != data_element.input_format) {
              // completely new data table type, so destroy previous one and
              // build a new one from scratch.
              auto& name_lookup =
                  ctx_.data_table_map_.get<QueryRendererContext::DataTableName>();
              auto itr = name_lookup.find(data_element.name);
              CHECK(itr != name_lookup.end());
              data_table =
                  createDataTable(data_element.json_location, ctx_, data_element.name);
              auto data_table_json =
                  std::dynamic_pointer_cast<BaseQueryDataTableJSON>(data_table);
              CHECK(data_table_json);
              name_lookup.replace(itr, data_table_json);

              data_events[static_cast<size_t>(RefEventType::kReplace)].push_back(
                  data_table_json);
            } else {
              auto data_table_json =
                  std::dynamic_pointer_cast<BaseQueryDataTableJSON>(data_table);
              CHECK(data_table_json);
              if (data_table_json->updateFromJSONObj(data_element.json_location, force)) {
                data_events[static_cast<size_t>(RefEventType::kUpdate)].push_back(
                    data_table_json);
              }
            }
          }

          unvisited_names.erase(data_element.name);
          visited_names.insert(data_element.name);
        };

        // NOTE: force_multi_layer_data_update is a bandaid fix for BE-5760. It will force
        // the re-execution of all sql queries if there is any difference with the data
        // section of sql-based data elements between successive renders. It is considered
        // a temporary bandaid in favor of correctness. See the jira issue for more
        // details.
        //
        // NOTE: this works under the assumption that the query is executed upon vega
        // parse. If that were to change to a lazy system, then this logic would likely
        // need changing, or could possibly be removed altogether.
        bool force_multi_layer_data_update = false;

        // need to iterate all the data elements in the vega to check for differences.
        // We'll cache the metadata for those elements here for use later when
        // creating/updating nodes.
        std::vector<DataElementInfo> all_data_elements;
        for (size_t i = 0; i < data_loc.size(); ++i) {
          auto const& data_element = all_data_elements.emplace_back(data_loc[i]);
          if (!force_multi_layer_data_update && data_loc.size() > 1 &&
              data_element.input_format == DataInputFormat::kSQL) {
            auto const curr_table_idx = ctx_.getDataIndex(data_element.name);
            if (curr_table_idx < 0 ||
                !ctx_.isJSONCacheUpToDate(
                    ctx_.data_table_map_[curr_table_idx]->getJsonPathRef(),
                    data_element.json_location)) {
              force_multi_layer_data_update = true;
            }
          }
        }

        for (size_t i = 0; i < data_loc.size(); ++i) {
          bool force = false;
          const auto data_item_loc = data_loc[i];
          auto const& data_element = all_data_elements[i];
          auto const& this_table_name = data_element.name;
          if (sourced_names.find(this_table_name) != sourced_names.end()) {
            continue;
          }

          RUNTIME_EX_ASSERT(visited_names.find(this_table_name) == visited_names.end(),
                            RapidJSONUtils::createJsonParseError(
                                data_item_loc,
                                "a data table with the name \"" + this_table_name +
                                    "\" already exists."));

          if (data_element.input_format == DataInputFormat::kSourced) {
            // Found a source data table. Source data tables have a direct dependency to
            // another data table. We need to ensure that the dependency (the source) is
            // properly created/updated before building the sourced table.
            auto sourced_table_name = getSourcedDataTableNameFromJSONObj(data_item_loc);

            if (visited_names.find(sourced_table_name) == visited_names.end()) {
              // the source has not been visited yet. Iterate through the data tables to
              // find it and then create/update it
              auto data_metadata_itr =
                  std::find_if(all_data_elements.begin() + i + 1,
                               all_data_elements.end(),
                               [&](auto const& data_element) {
                                 return data_element.name == sourced_table_name;
                               });

              RUNTIME_EX_ASSERT(data_metadata_itr != all_data_elements.end(),
                                RapidJSONUtils::createJsonParseError(
                                    data_item_loc,
                                    "Source data reference \"" + sourced_table_name +
                                        "\" does not exist in the vega."));

              build_data_table(*data_metadata_itr, force_multi_layer_data_update);
              sourced_names.insert(sourced_table_name);
            }

            if (!force_multi_layer_data_update) {
              // if the dependency data table was updated/replaced, we need to force
              // update the sourced data table so that the vega transforms are rebuilt
              // even tho they might not have changed in the vega. We'll iterate through
              // the to-be-fired data events looking for the dependency. If a
              // replace/update event for the dependency is found, we'll force update the
              // sourced table.
              for (const auto& updated_tables : data_events) {
                if (std::find_if(updated_tables.begin(),
                                 updated_tables.end(),
                                 [&sourced_table_name](const auto& data_table) {
                                   return data_table->getName() == sourced_table_name;
                                 }) != updated_tables.end()) {
                  force = true;
                  break;
                }
              }
            }
          }

          build_data_table(data_element, force_multi_layer_data_update || force);
        }

        // now remove any unused tables that may be lingering around
        auto& name_lookup =
            ctx_.data_table_map_.get<QueryRendererContext::DataTableName>();
        for (const auto& itr : unvisited_names) {
          auto data_table = ctx_.getDataTable(itr);
          data_table->markForDeletion();
          auto data_table_json =
              std::dynamic_pointer_cast<BaseQueryDataTableJSON>(data_table);
          CHECK(data_table_json);
          data_events[static_cast<size_t>(RefEventType::kRemove)].push_back(
              data_table_json);
          name_lookup.erase(itr);
        }
      } else {
        for (auto kv : ctx_.data_table_map_) {
          auto data_table = ctx_.getDataTable(kv->getNameRef());
          data_table->markForDeletion();
          auto data_table_json =
              std::dynamic_pointer_cast<BaseQueryDataTableJSON>(data_table);
          CHECK(data_table_json);
          data_events[static_cast<size_t>(RefEventType::kRemove)].push_back(
              data_table_json);
        }
        ctx_.data_table_map_.clear();
      }
    }

    //
    // Projections
    //
    std::array<std::vector<ProjectionShPtr>, static_cast<size_t>(RefEventType::kAll)>
        projection_events;
    {
      auto proj_loc =
          root_loc.getMember(JSONSchema_v1::kProjProp, JSONValueType::kArray, false);
      if (proj_loc.isValid()) {
        ProjectionShPtr projection;
        std::unordered_set<std::string> visited_names;
        std::unordered_set<std::string> unvisited_names;
        unvisited_names.reserve(ctx_.projection_config_map_.size());
        for (const auto& kv : ctx_.projection_config_map_) {
          unvisited_names.insert(kv->getNameRef());
        }

        for (size_t i = 0; i < proj_loc.size(); ++i) {
          const auto proj_item_loc = proj_loc[i];
          std::string projection_name = getProjectionNameFromJSONObj(proj_item_loc);
          RUNTIME_EX_ASSERT(visited_names.find(projection_name) == visited_names.end(),
                            RapidJSONUtils::createJsonParseError(
                                proj_item_loc,
                                "a projection with the name \"" + projection_name +
                                    "\" already exists."));

          projection = ctx_.getProjection(projection_name);
          if (!projection) {
            projection = createProjection(proj_item_loc, ctx_, projection_name);
            ctx_.projection_config_map_.push_back(projection);
          } else {
            // update from JSON obj
            // TODO(adb): if we template the projection based on data type, we may need to
            // match the scale ptr type checking below
            if (projection->updateFromJSONObj(proj_item_loc)) {
              projection_events[static_cast<size_t>(RefEventType::kUpdate)].push_back(
                  projection);
            }
          }

          unvisited_names.erase(projection_name);
          visited_names.insert(std::move(projection_name));
        }
        // remove any unused projections that may be lingering around
        auto& proj_name_lookup =
            ctx_.projection_config_map_.get<QueryRendererContext::ProjectionName>();
        for (const auto& unvisited_name : unvisited_names) {
          projection = ctx_.getProjection(unvisited_name);
          proj_name_lookup.erase(unvisited_name);
          projection_events[static_cast<size_t>(RefEventType::kRemove)].push_back(
              projection);
        }

      } else {
        for (const auto& kv : ctx_.projection_config_map_) {
          const auto projection = ctx_.getProjection(kv->getNameRef());
          projection_events[static_cast<size_t>(RefEventType::kRemove)].push_back(
              projection);
        }
        ctx_.projection_config_map_.clear();
      }
    }

    //
    // Scales
    //
    std::array<std::vector<ScaleShPtr>, static_cast<size_t>(RefEventType::kAll)>
        scale_events;
    {
      auto scale_loc =
          root_loc.getMember(JSONSchema_v1::kScaleProp, JSONValueType::kArray, false);
      if (scale_loc.isValid()) {
        ScaleShPtr scale;
        std::unordered_set<std::string> visited_names;
        std::unordered_set<std::string> unvisited_names;
        unvisited_names.reserve(ctx_.scale_config_map_.size());
        for (auto& kv : ctx_.scale_config_map_) {
          unvisited_names.insert(kv->getNameRef());
        }

        for (size_t i = 0; i < scale_loc.size(); ++i) {
          const auto scale_item_loc = scale_loc[i];
          std::string scale_name = getScaleNameFromJSONObj(scale_item_loc);

          RUNTIME_EX_ASSERT(
              visited_names.find(scale_name) == visited_names.end(),
              RapidJSONUtils::createJsonParseError(
                  scale_item_loc,
                  "a scale with the name \"" + scale_name + "\" already exists."));

          scale = ctx_.getScale(scale_name);

          if (!scale) {
            scale = createScale(scale_item_loc, ctx_, scale_name);
            CHECK(scale);
            ctx_.scale_config_map_.push_back(scale);

            // TODO(croot): add an Add event type?
          } else {
            // TODO(croot): scale config is changing. Need to validate any previously
            // existing references. One way to do this is store a map of all objects
            // changing in-place in order to validate.
            auto curr_scale_type = getScaleTypeFromJSONObj(scale_item_loc);
            auto* curr_accum_state = scale->getAccumState();
            auto curr_accum_type = curr_accum_state ? curr_accum_state->getType()
                                                    : AccumulatorType::kUndefined;
            QueryDataType range_data_type;
            if (scale->getType() != curr_scale_type ||
                curr_accum_type != getScaleAccumulatorTypeFromJSONObj(scale_item_loc) ||
                scale->getDomainDataType() !=
                    getScaleDomainDataTypeFromJSONObj(
                        scale_item_loc, ctx_, curr_scale_type) ||
                (range_data_type = scale->getRangeDataType()) !=
                    getScaleRangeDataTypeFromJSONObj(
                        scale_item_loc, ctx_, curr_scale_type) ||
                (range_data_type == QueryDataType::COLOR &&
                 getScaleRangeColorTypeFromJSONObj(scale_item_loc).first !=
                     scale->getRangeColorType())) {
              // completely new scale type, so destroy previous one and
              // build a new one from scratch.

              auto& name_lookup =
                  ctx_.scale_config_map_.get<QueryRendererContext::ScaleName>();
              auto itr = name_lookup.find(scale_name);
              CHECK(itr != name_lookup.end());
              auto prev_scale = *itr;
              scale = createScale(scale_item_loc, ctx_, scale_name);
              name_lookup.replace(itr, scale);
              prev_scale->markForDeletion();

              scale_events[static_cast<size_t>(RefEventType::kReplace)].push_back(scale);
            } else {
              if (scale->updateFromJSONObj(scale_item_loc)) {
                scale_events[static_cast<size_t>(RefEventType::kUpdate)].push_back(scale);
              }
            }
          }

          unvisited_names.erase(scale_name);
          visited_names.insert(std::move(scale_name));
        }

        // now remove any unused scales that may be lingering around
        auto& scale_name_lookup =
            ctx_.scale_config_map_.get<QueryRendererContext::ScaleName>();
        for (const auto& unvisited_name : unvisited_names) {
          scale = ctx_.getScale(unvisited_name);
          scale->markForDeletion();
          scale_name_lookup.erase(unvisited_name);
          scale_events[static_cast<size_t>(RefEventType::kRemove)].push_back(scale);
        }

      } else {
        for (auto& kv : ctx_.scale_config_map_) {
          const auto scale = ctx_.getScale(kv->getNameRef());
          scale->markForDeletion();
          scale_events[static_cast<size_t>(RefEventType::kRemove)].push_back(scale);
        }
        ctx_.scale_config_map_.clear();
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
          if (i == ctx_.mark_configs_.size()) {
            ctx_.mark_configs_.emplace_back(createMark(mark_item_loc, ctx_));
          } else {
            // do an update
            if (ctx_.mark_configs_[i]->getType() !=
                getMarkTypeFromJSONObj(mark_item_loc)) {
              ctx_.mark_configs_[i] = createMark(mark_item_loc, ctx_);
            } else {
              ctx_.mark_configs_[i]->updateFromJSONObj(mark_item_loc);
            }
          }
        }

        if (i < ctx_.mark_configs_.size()) {
          ctx_.mark_configs_.resize(i);
        }
      } else {
        ctx_.mark_configs_.clear();
      }
    }

    // setting ownership of the json document to the ctx.
    // NOTE: json_document should not be used after this point
    ctx_.json_cache_ = std::move(json_document);

    // now fire events so dependencies are cleaned and validated
    for (size_t i = 0; i < data_events.size(); ++i) {
      for (auto& data : data_events[i]) {
        ctx_.fireRefEvent(static_cast<RefEventType>(i), data);
      }
    }

    for (size_t i = 0; i < projection_events.size(); ++i) {
      for (auto& projection : projection_events[i]) {
        ctx_.fireRefEvent(static_cast<RefEventType>(i), projection);
      }
    }

    for (size_t i = 0; i < scale_events.size(); ++i) {
      for (auto& scale : scale_events[i]) {
        ctx_.fireRefEvent(static_cast<RefEventType>(i), scale);
      }
    }

    // validate the render order after all updates
    std::unordered_set<std::string> visited_accumulators;
    std::string active_accumulator, curr_accumulator;

    for (size_t i = 0; i < ctx_.mark_configs_.size(); ++i) {
      if (ctx_.mark_configs_[i]->hasAccumulator()) {
        curr_accumulator = ctx_.mark_configs_[i]->getAccumulatorScaleName();
        if (active_accumulator != curr_accumulator) {
          active_accumulator = curr_accumulator;
          auto rtn_pair = visited_accumulators.insert(curr_accumulator);
          RUNTIME_EX_ASSERT(
              rtn_pair.second,
              "Invalid render order. All geometry layers that use accumulator scales "
              "must be rendered "
              "one after the other. There are at least 2 layers using the accumulator "
              "scale \"" +
                  curr_accumulator +
                  "\" that are separated by layers not using this accumulator.");
        }
      } else {
        active_accumulator = "";
      }
    }
  }
}

}  // namespace QueryRenderer
