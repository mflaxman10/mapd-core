#include "QueryRenderer/Marks/RenderPropertyContainer.h"

#include <array>

#include "Analyzer/Analyzer.h"
#include "GfxDriver/RenderLogger.h"
#include "QueryRenderer/Cache/RowIdHitTestOffsetData.h"
#include "QueryRenderer/Data/BaseQueryDataTable.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/StringUtils.h"

namespace QueryRenderer {

namespace {
RenderPropertyContainer::ValidateFunc validateNumPropFunc() {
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

RenderPropertyContainer::ValidateFunc validateColorPropFunc() {
  return [](const std::string& prop_name, const JSONLocation& json_loc) {
    CHECK(json_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
    RUNTIME_EX_ASSERT((json_loc.isObject() || json_loc.isString()) || json_loc.isInt() ||
                          json_loc.isUint(),
                      RapidJSONUtils::createJsonParseError(
                          json_loc,
                          "\"" + prop_name +
                              "\" mark color property must be a scale/data reference, a "
                              "string, or a color packed into a 32-bit int/uint."));
  };
}

RenderPropertyContainer::ValidateFunc validateEnumPropFunc() {
  return [](const std::string& prop_name, const JSONLocation& json_loc) {
    CHECK(json_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
    RUNTIME_EX_ASSERT(
        json_loc.isInt() || json_loc.isUint64() || json_loc.isString(),
        RapidJSONUtils::createJsonParseError(json_loc,
                                             "\"" + prop_name +
                                                 "\" mark enum property must be an enum "
                                                 "value (i.e. an int or a string)."));
  };
}

}  // namespace

RenderPropertyContainer::RenderPropertyContainer(
    QueryRendererContext& ctx,
    BaseRenderProperty::BaseMarkFacade& mark_facade,
    std::vector<RenderPropertyCreateInfo>&& create_infos)
    : key{"key", ctx, mark_facade}
    , x{"x", ctx, mark_facade}
    , y{"y", ctx, mark_facade}
    , opacity{"opacity", ctx, mark_facade}
    , ctx_{ctx}
    , mark_facade_{mark_facade}
    , create_infos_{std::move(create_infos)}
    , prop_types_{RenderPropertyCreateInfo::Type::kNone}
    , is_fill_active_{false}
    , is_stroke_active_{false} {
  //
  // Create props
  //
  using type = RenderPropertyCreateInfo::Type;
  for (auto const& ci : create_infos_) {
    // Check for duplicates
    CHECK(!any_bits_set(prop_types_ & ci.type))
        << "Duplicate RenderPropertyType " << ci.type
        << ". A RenderPropertyType can only be declared once";

    switch (ci.type) {
      case type::kExtendedCoords:
        // Do nothing for now
        break;
      case type::kFillColor:
        fill_color = createProperty(CreateType::kColor, "fillColor", ci);
        break;
      case type::kFillOpacity:
        fill_opacity = createProperty(CreateType::kFloat, "fillOpacity", ci);
        break;
      case type::kStrokeColor:
        stroke_color = createProperty(CreateType::kColor, "strokeColor", ci);
        break;
      case type::kStrokeOpacity:
        stroke_opacity = createProperty(CreateType::kFloat, "strokeOpacity", ci);
        break;
      case type::kStrokeWidth:
        stroke_width = createProperty(CreateType::kFloat, "strokeWidth", ci);
        break;
      case type::kLineJoinType:
        line_join_type = createProperty(CreateType::kEnum, "lineJoin", ci);
        break;
      case type::kMiterLimit:
        miter_limit = createProperty(CreateType::kFloat, "miterLimit", ci);
        break;
      default:
        UNREACHABLE() << "Unknown RenderPropertyType";
    }
    prop_types_ |= ci.type;
  }

  // Sanity check combinations (relax these?)
  if (any_bits_set(prop_types_ & type::kFillOpacity)) {
    CHECK(any_bits_set(prop_types_ & type::kFillColor))
        << "FillColor must accompany FillOpacity";
  }
  if (any_bits_set(prop_types_ & type::kStrokeOpacity)) {
    CHECK(any_bits_set(prop_types_ & type::kStrokeColor))
        << "StrokeColor must accompany StrokeOpacity";
  }
}

JSONLocation RenderPropertyContainer::initPropFromJSONObj(
    const bool data_changed,
    const JSONLocation& prop_loc,
    BaseRenderProperty* prop,
    const RenderPropertyValue& default_value,
    ValidateFunc validate_type_func,
    JSONParseEmptyCBFunc post_empty_func,
    JSONParseCBFunc post_update_func,
    JSONParseCBFunc post_data_update_func,
    JSONParseCBFunc post_up_to_date_func) {
  auto prop_name = prop->getName();
  auto const prop_item_loc = prop_loc.getMember(prop_name);
  auto const& data = mark_facade_.getDataPtr();
  if (prop_item_loc.isValid()) {
    auto const prev_path = prop->getJsonPath();
    auto const prop_json_path = prop_item_loc.getPathRef();
    if (!ctx_.isJSONCacheUpToDate(prev_path, prop_item_loc)) {
      if (validate_type_func) {
        validate_type_func(prop_name, prop_item_loc);
      }
      prop->initializeFromJSONObj(prop_item_loc, data);
      if (post_update_func) {
        post_update_func(prop, prop_item_loc);
      }
    } else if (data_changed) {
      prop->initializeFromJSONObj(prop_item_loc, data);
      if (post_data_update_func) {
        post_data_update_func(prop, prop_item_loc);
      }
    } else {
      prop->updateJsonPath(prop_json_path);
      if (post_up_to_date_func) {
        post_up_to_date_func(prop, prop_item_loc);
      }
    }
  } else {
    // clear the property of all scale/data references
    prop->clear();
    if (post_empty_func) {
      post_empty_func(prop, prop_loc, default_value);
    }
  }

  return prop_item_loc;
}

std::unique_ptr<BaseRenderProperty> RenderPropertyContainer::createProperty(
    const CreateType type,
    const std::string& name,
    const RenderPropertyCreateInfo& ci) {
  static constexpr std::array<RenderPropertyFlagBits,
                              static_cast<int>(CreateType::kCOUNT)>
      kDefaultFlagBits = {RenderProperty<float>::kDefaultFlagBits,
                          ColorRenderProperty::kDefaultFlagBits,
                          EnumRenderProperty::kDefaultFlagBits};

  RenderPropertyFlagBits flag_bits = ci.flag_bits;
  if (flag_bits == RenderPropertyFlagBits::kUnspecified) {
    flag_bits = kDefaultFlagBits[static_cast<int>(type)];
  }
  switch (type) {
    case CreateType::kFloat:
      return std::make_unique<RenderProperty<float>>(name, ctx_, mark_facade_, flag_bits);
    case CreateType::kColor:
      return std::make_unique<ColorRenderProperty>(name, ctx_, mark_facade_, flag_bits);
    case CreateType::kEnum:
      return std::make_unique<EnumRenderProperty>(
          name, ci.data_type, ctx_, mark_facade_, flag_bits, ci.string_convert_func);
    case CreateType::kCOUNT:
      CHECK(false) << "Invalid CreateType: kCOUNT";
  }
  UNREACHABLE();
  return nullptr;
}

void RenderPropertyContainer::initFromJSONObj(const JSONLocation& obj_loc,
                                              bool data_changed) {
  auto const prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  auto prev_path = properties_json_path_;
  properties_json_path_ = prop_loc.getPathRef();
  bool did_structure_change = false;

  auto const obj_num_check = validateNumPropFunc();
  auto const obj_color_check = validateColorPropFunc();
  auto const obj_enum_check = validateEnumPropFunc();

  //
  // Callbacks for default values for optional props that are not in the JSON
  //
  // Require casting to the derived RenderProperty type
  // TODO(scb): This can likely be consolidated by moving RenderPropertyValue to
  // BaseRenderProperty with get/set methods
  JSONParseEmptyCBFunc default_float_initializer =
      [](BaseRenderProperty* prop,
         const JSONLocation&,
         const RenderPropertyValue& default_value) {
        auto float_prop = static_cast<RenderProperty<float>*>(prop);
        CHECK(std::holds_alternative<float>(default_value));
        float_prop->initializeValue(std::get<float>(default_value));
      };

  JSONParseEmptyCBFunc default_color_initializer =
      [](BaseRenderProperty* prop,
         const JSONLocation&,
         const RenderPropertyValue& default_value) {
        auto color_prop = static_cast<ColorRenderProperty*>(prop);
        CHECK(std::holds_alternative<gfx::ColorUnion>(default_value));
        color_prop->initializeValue(std::get<gfx::ColorUnion>(default_value));
      };

  JSONParseEmptyCBFunc default_enum_initializer =
      [](BaseRenderProperty* prop,
         const JSONLocation&,
         const RenderPropertyValue& default_value) {
        auto enum_prop = static_cast<EnumRenderProperty*>(prop);
        CHECK(std::holds_alternative<int>(default_value));
        enum_prop->initializeValue(std::get<int>(default_value));
      };

  // Error callback for required properties that are not in the JSON
  JSONParseEmptyCBFunc required_prop_initializer = [this](BaseRenderProperty* prop,
                                                          const JSONLocation& prop_loc,
                                                          const RenderPropertyValue&) {
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        prop_loc,
        "\"" + prop->getName() + "\" mark property must exist for \"" +
            makeLowerCase(to_string(mark_facade_.getType())) + "\" marks."));
  };

  //
  // Funcs to use for initializing properties based on RenderProperty type
  // pass correct empty callback to either error or use default value
  //
  // TODO(scb): This can likely be consolidated by moving RenderPropertyValue to
  // BaseRenderProperty with get/set methods
  auto init_float_prop = [&](auto* prop, auto is_required, auto const& default_value) {
    initPropFromJSONObj(
        data_changed,
        prop_loc,
        prop,
        default_value,
        obj_num_check,
        is_required ? required_prop_initializer : default_float_initializer);
  };

  auto init_color_prop = [&](auto* prop, auto is_required, auto const& default_value) {
    auto* color_prop = static_cast<ColorRenderProperty*>(prop);
    auto prev_color_type = color_prop->getColorType();
    initPropFromJSONObj(
        data_changed,
        prop_loc,
        prop,
        default_value,
        obj_color_check,
        is_required ? required_prop_initializer : default_color_initializer);
    return color_prop->getColorType() != prev_color_type;
  };

  auto init_enum_prop = [&](auto* prop, auto is_required, auto const& default_value) {
    initPropFromJSONObj(
        data_changed,
        prop_loc,
        prop,
        default_value,
        obj_enum_check,
        is_required ? required_prop_initializer : default_enum_initializer);
  };

  //
  // Initialize properties
  //

  // Common properties (TODO: use RenderPropertyCreateInfos)
  using type = RenderPropertyCreateInfo::Type;
  if (!any_bits_set(prop_types_ & type::kExtendedCoords)) {
    // Skip x and y if Mark is using extended coords until the container supports them
    init_float_prop(&x, true, RenderPropertyValue());
    init_float_prop(&y, true, RenderPropertyValue());
  }
  init_float_prop(&opacity, false, RenderPropertyValue(1.0f));

  // Loop over props and update
  for (auto const& ci : create_infos_) {
    switch (ci.type) {
      case type::kNone:
        CHECK(false) << "Invalid RenderPropertyCreateInfo - must specify a type";
        break;
      case type::kExtendedCoords:
        // Do nothing (Mark implementation will handle it for now)
        break;
      case type::kFillColor:
        did_structure_change =
            init_color_prop(fill_color.get(), ci.is_required, ci.default_value) ||
            did_structure_change;
        break;
      case type::kFillOpacity:
        init_float_prop(fill_opacity.get(), ci.is_required, ci.default_value);
        break;
      case type::kStrokeColor:
        did_structure_change =
            init_color_prop(stroke_color.get(), ci.is_required, ci.default_value) ||
            did_structure_change;
        break;
      case type::kStrokeOpacity:
        init_float_prop(stroke_opacity.get(), ci.is_required, ci.default_value);
        break;
      case type::kStrokeWidth:
        init_float_prop(stroke_width.get(), ci.is_required, ci.default_value);
        break;
      case type::kLineJoinType:
        init_enum_prop(line_join_type.get(), ci.is_required, ci.default_value);
        break;
      case type::kMiterLimit:
        init_float_prop(miter_limit.get(), ci.is_required, ci.default_value);
        break;
    }
  }

  //
  // Set active flags for Fill and Stroke and validate opacities if accumulation active
  //
  auto validate_color_opacities = [this, &prop_loc](auto const* color_base_prop,
                                                    auto const* opacity_base_prop) {
    auto const* color_prop = dynamic_cast<const ColorRenderProperty*>(color_base_prop);
    CHECK(color_prop);

    // color opacity property may be null
    auto const* color_opacity_prop =
        dynamic_cast<const RenderProperty<float>*>(opacity_base_prop);
    //
    // Validate that opacity is 1 if accumulation active for property
    //
    // opacities must be a uniform set to 1.0 if accumulating
    // TODO(croot): use opacity as a weight when accumulating

    if (color_prop->hasAccumulator()) {
      bool color_opacity_is_one = color_opacity_prop
                                      ? (!color_opacity_prop->isDataDriven() &&
                                         color_opacity_prop->getUniformValue() >= 1.0f)
                                      : true;
      bool opacity_is_one = !opacity.isDataDriven() && opacity.getUniformValue() >= 1.0f;

      RUNTIME_EX_ASSERT(
          opacity_is_one && color_opacity_is_one,
          RapidJSONUtils::createJsonParseError(
              prop_loc,
              "Color property \"" + color_base_prop->getName() +
                  "\" is referencing an accumulator scale. The \"" + opacity.getName() +
                  (color_opacity_prop ? "\" and \"" + color_opacity_prop->getName()
                                      : "") +
                  "\" properties need to be explicitly set to 1 (without a scale "
                  "reference) or removed "
                  "from the vega. Opacities < 1 are currently unsupported with "
                  "accumulation rendering."));
    }

    //
    // return true if the color may have any opacity (is not transparent)
    // used to set 'active' flags for fill and stroke
    //
    bool opacity_active = true;
    if (opacity_base_prop) {
      auto const* opacity_prop =
          dynamic_cast<const RenderProperty<float>*>(opacity_base_prop);
      CHECK(opacity_prop);
      opacity_active =
          opacity_prop->isDataDriven() || opacity_prop->getUniformValue() > 0;
    }
    return opacity_active &&
           (color_prop->isDataDriven() || color_prop->getUniformValue().opacity()) &&
           (opacity.isDataDriven() || opacity.getUniformValue() > 0);
  };

  // Check fill color active
  if (any_bits_set(prop_types_ & type::kFillColor)) {
    auto prev_is_active = is_fill_active_;
    is_fill_active_ = validate_color_opacities(fill_color.get(), fill_opacity.get());
    did_structure_change = did_structure_change || (prev_is_active != is_fill_active_);
  }

  // Check stroke color active
  if (any_bits_set(prop_types_ & type::kStrokeColor)) {
    auto prev_is_active = is_stroke_active_;
    is_stroke_active_ =
        validate_color_opacities(stroke_color.get(), stroke_opacity.get());
    // if color is visible, check if stroke width is > 0
    if (is_stroke_active_ && stroke_width) {
      auto const* stroke_width_prop =
          dynamic_cast<const RenderProperty<float>*>(stroke_width.get());
      CHECK(stroke_width_prop);
      is_stroke_active_ =
          (stroke_width->isDataDriven() || stroke_width_prop->getUniformValue() > 0);
    }
    did_structure_change = did_structure_change || (prev_is_active != is_stroke_active_);
  }

  // Notify material if it needs to rebuild
  if (did_structure_change) {
    mark_facade_.notifyChanged(BaseRenderProperty::ChangeType::kStructure);
  }
}

bool RenderPropertyContainer::isFillActive() const {
  return is_fill_active_;
}

bool RenderPropertyContainer::isStrokeActive() const {
  return is_stroke_active_;
}

std::pair<bool, bool> RenderPropertyContainer::initIds(const bool data_changed,
                                                       QueryDataTableShPtr data) {
  RENDER_LOG_SCOPE();
  bool ids_changed = data_changed;
  auto const prev_size = ids.size();
  static constexpr RenderPropertyFlagBits id_prop_flag_bits{
      RenderPropertyFlagBits::kFlexibleType |
      RenderPropertyFlagBits::kResetOnEmptyDataUpdate};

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
              ids.emplace_back("id",  // property name
                               ctx_,  // context
                               mark_facade_,
                               id_prop_flag_bits);
              start_idx++;
            }
            // Build other ids, with the name id[1-2]
            for (auto i = start_idx; i < num_ids; ++i) {
              ids.emplace_back(
                  "id" + std::to_string(i), ctx_, mark_facade_, id_prop_flag_bits);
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
            ids.emplace_back("id", ctx_, mark_facade_, id_prop_flag_bits);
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

std::ostream& operator<<(std::ostream& os, RenderPropertyCreateInfo::Type property_type) {
  using type = RenderPropertyCreateInfo::Type;
  switch (property_type) {
    case type::kNone:
      os << "kNone";
      break;
    case type::kExtendedCoords:
      os << "kExtendedCoords";
      break;
    case type::kFillColor:
      os << "kFillColor";
      break;
    case type::kFillOpacity:
      os << "kFillOpacity";
      break;
    case type::kStrokeColor:
      os << "kStrokeColor";
      break;
    case type::kStrokeOpacity:
      os << "kStrokeOpacity";
      break;
    case type::kStrokeWidth:
      os << "kStrokeWidth";
      break;
    case type::kLineJoinType:
      os << "kLineJoinType";
      break;
    case type::kMiterLimit:
      os << "kMiterLimit";
      break;
  }
  return os;
}

}  // namespace QueryRenderer
