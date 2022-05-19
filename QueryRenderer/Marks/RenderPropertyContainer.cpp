#include "QueryRenderer/Marks/RenderPropertyContainer.h"

#include "Analyzer/Analyzer.h"
#include "GfxDriver/RenderLogger.h"
#include "QueryRenderer/Cache/RowIdHitTestOffsetData.h"
#include "QueryRenderer/Data/BaseQueryDataTable.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/QueryRendererContext.h"

namespace QueryRenderer {

namespace {
using ValidateFunc = std::function<void(const std::string&, const JSONLocation&)>;
using JSONParseCBFunc = std::function<void(const JSONLocation&)>;

ValidateFunc validateNumPropFunc() {
  return [](const std::string& prop_name, const JSONLocation& json_loc) {
    CHECK(json_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
    RUNTIME_EX_ASSERT(
        (json_loc.isObject() || json_loc.isNumber()),
        RapidJSONUtils::createJsonParseError(
            json_loc,
            "\"" + prop_name +
                "\" mark property must be a scale/data reference or a number."));
  };
}

JSONLocation initPropFromJSONObj(QueryRendererContext& ctx,
                                 const QueryDataTableShPtr& data,
                                 const bool data_changed,
                                 const JSONLocation& prop_loc,
                                 BaseRenderProperty* prop,
                                 const rapidjson::Pointer& properties_json_path,
                                 ValidateFunc validate_type_func,
                                 JSONParseCBFunc post_update_func,
                                 JSONParseCBFunc post_data_update_func,
                                 JSONParseCBFunc post_up_to_date_func,
                                 JSONParseCBFunc post_empty_func) {
  auto prop_name = prop->getName();
  auto const prop_item_loc = prop_loc.getMember(prop_name);
  if (prop_item_loc.isValid()) {
    auto const prev_path = prop->getJsonPath();
    auto const prop_json_path = prop_item_loc.getPathRef();
    if (!ctx.isJSONCacheUpToDate(prev_path, prop_item_loc)) {
      if (validate_type_func) {
        validate_type_func(prop_name, prop_item_loc);
      }
      prop->initializeFromJSONObj(prop_item_loc, data);
      if (post_update_func) {
        post_update_func(prop_item_loc);
      }
    } else if (data_changed) {
      prop->initializeFromJSONObj(prop_item_loc, data);
      if (post_data_update_func) {
        post_data_update_func(prop_item_loc);
      }
    } else {
      prop->updateJsonPath(prop_json_path);
      if (post_up_to_date_func) {
        post_up_to_date_func(prop_item_loc);
      }
    }
  } else {
    // clear the property of all scale/data references
    prop->clear();
    if (post_empty_func) {
      post_empty_func(prop_loc);
    }
  }

  return prop_item_loc;
}

}  // namespace

RenderPropertyContainer::RenderPropertyContainer(
    QueryRendererContext& ctx,
    BaseRenderProperty::BaseMarkFacade& mark_facade)
    : key{"key", ctx, mark_facade, true}
    , x{"x", ctx, mark_facade}
    , y{"y", ctx, mark_facade}
    , opacity{"opacity", ctx, mark_facade}
    , ctx_{ctx}
    , mark_facade_{mark_facade} {}

void RenderPropertyContainer::initFromJSONObj(const JSONLocation& obj_loc,
                                              bool data_changed) {
  auto const prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  auto prev_path = properties_json_path_;
  properties_json_path_ = prop_loc.getPathRef();

  auto const obj_num_check = validateNumPropFunc();
  auto const init_prop_func = [this, data_changed](auto const& prop_loc,
                                                   auto* prop,
                                                   auto validate_type_func,
                                                   auto post_empty_func) {
    return initPropFromJSONObj(ctx_,
                               mark_facade_.getDataPtr(),
                               data_changed,
                               prop_loc,
                               prop,
                               properties_json_path_,
                               validate_type_func,
                               nullptr /*post_update_func*/,
                               nullptr /*post_data_update_func*/,
                               nullptr /*post_up_to_date_func*/,
                               post_empty_func);
  };

  auto make_err_string = [this](const BaseRenderProperty& prop) {
    return std::string{"\"" + prop.getName() + "\" mark property must exist for \"" +
                       makeLowerCase(to_string(mark_facade_.getType())) + "\" marks."};
  };

  init_prop_func(prop_loc,
                 &x,
                 obj_num_check,
                 [this, &prop_loc, &make_err_string](const JSONLocation&) {
                   THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                       prop_loc, make_err_string(x)));
                 });

  init_prop_func(prop_loc,
                 &y,
                 obj_num_check,
                 [this, &prop_loc, &make_err_string](const JSONLocation&) {
                   THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                       prop_loc, make_err_string(y)));
                 });

  init_prop_func(prop_loc, &opacity, obj_num_check, [this](const JSONLocation&) {
    opacity.initializeValue(1.0f);
  });
}

std::pair<bool, bool> RenderPropertyContainer::initIds(const bool data_changed,
                                                       QueryDataTableShPtr data) {
  RENDER_LOG_SCOPE();
  bool ids_changed = data_changed;
  auto const prev_size = ids.size();

  if (ctx_.doHitTest()) {
    BaseQueryDataTableSQL* sql_data_table = nullptr;
    const RowIdHitTestOffsetData* rowid_offsets = nullptr;
    bool rowid_offsets_found = false;
    bool is_hittesting_enabled = true;

    if (!ids_changed) {
      if (!data) {
        // This mark isn't referencing any data tables, so there's no rowids to be found.
        ids.clear();
      } else {
        sql_data_table = dynamic_cast<BaseQueryDataTableSQL*>(data.get());
        is_hittesting_enabled =
            sql_data_table ? sql_data_table->getRenderQueryOptions().isHitTestingEnabled()
                           : true;
        rowid_offsets = sql_data_table ? sql_data_table->getRowIdOffsetData() : nullptr;
        rowid_offsets_found = true;

        if (rowid_offsets && rowid_offsets->rowid_cols.size() != ids.size()) {
          ids_changed = true;
        } else {
          // Double check existing ids for discrepencies between data references. All id
          // properties should reference the same data table.
          for (auto const& id : ids) {
            if (id.getDataTablePtr() != data) {
              ids_changed = true;
              break;
            }
          }
        }
      }
    }

    if (ids_changed) {
      // Set id properties according to all rowids columns from data table - named
      // "rowid", "rowid0", "rowid1".
      CHECK(data);

      if (!rowid_offsets_found) {
        sql_data_table = dynamic_cast<BaseQueryDataTableSQL*>(data.get());
        is_hittesting_enabled =
            sql_data_table ? sql_data_table->getRenderQueryOptions().isHitTestingEnabled()
                           : true;
        rowid_offsets = sql_data_table ? sql_data_table->getRowIdOffsetData() : nullptr;
      }
      if (rowid_offsets && rowid_offsets->rowid_cols.size()) {
        // NOTE: in the case that an aggregate query is performed, "rowid" is injected
        // into the rendered result set for hit-testing. In this case, the rowid_cols from
        // the offset data should be empty, hence the rowid_cols.size() check above.
        auto const& rowid_attrs = rowid_offsets->rowid_cols;
        auto const num_ids = rowid_attrs.size();

        if (num_ids != ids.size()) {
          // Destroy/create id properties where appropriate
          if (num_ids < ids.size()) {
            // deleting unused id properties off the end of the vector. NOTE: not using
            // vector::rebuild() here because the RenderProperty class does not have a
            // default constructor defined, nor can we use vector::erase() because
            // RenderProperty class is not MoveAssignable. Popping each off the end is the
            // only way given constructor limitations.
            for (auto i = num_ids; i < ids.size(); ++i) {
              ids.pop_back();
            }
          } else {
            auto start_idx = ids.size();
            if (!start_idx) {
              // The first id prop must be named "id" to align with shaders.
              ids.emplace_back(
                  "id",  // property name
                  ctx_,  // context
                  mark_facade_,
                  false,  // cannot use scales
                  true,   // is a flexible type, so can be int/uint/int64/uint64
                  false,  // cannot use accumulation
                  false,  // is not a color
                  true);  // resets itself when no data is present
              start_idx++;
            }
            // Build other ids, with the name id[1-2]
            for (auto i = start_idx; i < num_ids; ++i) {
              ids.emplace_back("id" + std::to_string(i),
                               ctx_,
                               mark_facade_,
                               false,
                               true,
                               false,
                               false,
                               true);
            }
          }
        }

        for (size_t i = 0; i < num_ids; ++i) {
          ids[i].initializeFromData(rowid_attrs[i]->get_resname(), data);
        }
      } else if (is_hittesting_enabled) {
        // Look for a "rowid" column in the data.
        auto data_attrs = data->getAllAttrNames();
        bool found_row_id = false;
        for (auto const& attr : data_attrs) {
          if (attr == DataTable::kDefaultIdColumnName) {
            found_row_id = true;
            break;
          }
        }

        if (found_row_id) {
          if (ids.size() == 0) {
            ids.emplace_back("id", ctx_, mark_facade_, false, true, false, false, true);
          } else {
            for (size_t i = 1; i < ids.size(); ++i) {
              ids.pop_back();
            }
          }

          ids[0].initializeFromData(DataTable::kDefaultIdColumnName, data);
        } else {
          ids.clear();
        }
      } else {
        ids.clear();
      }
    }
  } else {
    // Hit-testing is not configured for this user
    ids.clear();
  }

  if (ids.size() != prev_size) {
    return {true, true};
  }
  if (ids_changed) {
    return {false, true};
  }
  return {false, false};
}

}  // namespace QueryRenderer
