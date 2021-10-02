#include "QueryRenderer/Marks/SymbolMark_Proc.h"

#include <iterator>
#include <regex>

#include <boost/algorithm/string/find.hpp>

#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "Shared/scope.h"

using namespace gl;

namespace QueryRenderer {

using ::gfx::ShaderManager;
using ::gfx::ShaderStage;
using ShaderBuilder = ::gfx::ShaderManager::Builder;

namespace {

// This determines if the shape is constant or scale mapped
bool isEnumExplicitlyDefined(const EnumRenderProperty& enum_prop, int gpu_id = -1) {
  if (gpu_id >= 0) {
    return !enum_prop.usesScaleConfig() && !enum_prop.hasVboPtr(gpu_id) &&
           !enum_prop.hasSsboPtr(gpu_id);
  } else {
    return !enum_prop.usesScaleConfig() && !enum_prop.hasVboPtr() &&
           !enum_prop.hasSsboPtr();
  }
}

SymbolMark_Proc::CoordDimensionTypes getPosAndDimensionTypes(
    const rapidjson::Pointer& x_json_path,
    const rapidjson::Pointer& x2_json_path,
    const rapidjson::Pointer& xc_json_path,
    const rapidjson::Pointer& y_json_path,
    const rapidjson::Pointer& y2_json_path,
    const rapidjson::Pointer& yc_json_path) {
  SymbolMark_Proc::CoordinateType x(SymbolMark_Proc::CoordinateType::kPrimary),
      y(SymbolMark_Proc::CoordinateType::kPrimary);
  SymbolMark_Proc::DimensionType width(SymbolMark_Proc::DimensionType::kValue),
      height(SymbolMark_Proc::DimensionType::kValue);

  if (!RapidJSONUtils::isValidPath(x_json_path)) {
    if (RapidJSONUtils::isValidPath(x2_json_path)) {
      x = SymbolMark_Proc::CoordinateType::kSecondary;
    } else if (RapidJSONUtils::isValidPath(xc_json_path)) {
      x = SymbolMark_Proc::CoordinateType::kCenter;
    }
  } else if (RapidJSONUtils::isValidPath(x2_json_path)) {
    width = SymbolMark_Proc::DimensionType::kCoords;
  }

  if (!RapidJSONUtils::isValidPath(y_json_path)) {
    if (RapidJSONUtils::isValidPath(y2_json_path)) {
      y = SymbolMark_Proc::CoordinateType::kSecondary;
    } else if (RapidJSONUtils::isValidPath(yc_json_path)) {
      y = SymbolMark_Proc::CoordinateType::kCenter;
    }
  } else if (RapidJSONUtils::isValidPath(y2_json_path)) {
    height = SymbolMark_Proc::DimensionType::kCoords;
  }

  return {x, y, width, height};
}

const RenderProperty<float>* getPropFromCoordType(
    const SymbolMark_Proc::CoordinateType coord_type,
    const RenderProperty<float>& primary,
    const RenderProperty<float>& secondary,
    const RenderProperty<float>& center) {
  switch (coord_type) {
    case SymbolMark_Proc::CoordinateType::kPrimary:
      return &primary;
    case SymbolMark_Proc::CoordinateType::kSecondary:
      return &secondary;
    case SymbolMark_Proc::CoordinateType::kCenter:
      return &center;
  }
  CHECK(false);
  return nullptr;
}

enum SymbolFlagBits {
  kNone = 0,
  kXYSymmetry = 1 << 0,
  kXSymmetry = 1 << 1,
  kCircle = 1 << 2,
  kTriangle = 1 << 3,
  kUseWindingNumberTest = 1 << 4
};

namespace glm {
struct vec2 {
  constexpr explicit vec2(float x, float y) : x{x}, y{y} {}
  float x, y;
};
}  // namespace glm

struct SymbolDef {
  uint8_t flags{0u};
  uint8_t segment_count{0u};
  std::vector<glm::vec2> vertices;
};

SymbolDef get_symbol_def(const SymbolShapeType symbol_type) {
  SymbolDef rtn = {};
  switch (symbol_type) {
    case SymbolShapeType::kCircle:
      rtn.flags = SymbolFlagBits::kCircle;
      break;
    case SymbolShapeType::kSquare:
      rtn.flags = SymbolFlagBits::kXYSymmetry;
      rtn.vertices = {
          glm::vec2(0.0f, 1.0f), glm::vec2(1.0f, 1.0f), glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kCross:
      rtn.flags = SymbolFlagBits::kXYSymmetry | SymbolFlagBits::kUseWindingNumberTest;
      rtn.vertices = {glm::vec2(0.0f, 1.0f),
                      glm::vec2(0.3333f, 1.0f),
                      glm::vec2(0.3333f, 0.3333f),
                      glm::vec2(1.0f, 0.3333f),
                      glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kDiamond:
      rtn.flags = SymbolFlagBits::kXYSymmetry;
      rtn.vertices = {glm::vec2(0.0f, 1.0f), glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kHexagonHoriz:
      rtn.flags = SymbolFlagBits::kXYSymmetry;
      rtn.vertices = {
          glm::vec2(0.0f, 1.0f), glm::vec2(1.0f, 0.5f), glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kHexagonVert:
      rtn.flags = SymbolFlagBits::kXYSymmetry;
      rtn.vertices = {
          glm::vec2(0.0f, 1.0f), glm::vec2(0.5f, 1.0f), glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kTriangleUp:
      rtn.flags = SymbolFlagBits::kTriangle;
      rtn.vertices = {glm::vec2(0.0f, 1.0f),
                      glm::vec2(-1.0f, -1.0f),
                      glm::vec2(1.0f, -1.0f),
                      glm::vec2(0.0f, 1.0f)};
      break;
    case SymbolShapeType::kTriangleDown:
      rtn.flags = SymbolFlagBits::kTriangle;
      rtn.vertices = {glm::vec2(0.0f, -1.0f),
                      glm::vec2(-1.0f, 1.0f),
                      glm::vec2(1.0f, 1.0f),
                      glm::vec2(0.0f, -1.0f)};
      break;
    case SymbolShapeType::kTriangleLeft:
      rtn.flags = SymbolFlagBits::kTriangle;
      rtn.vertices = {glm::vec2(-1.0f, 0.0f),
                      glm::vec2(1.0f, -1.0f),
                      glm::vec2(1.0f, 1.0f),
                      glm::vec2(-1.0f, 0.0f)};
      break;
    case SymbolShapeType::kTriangleRight:
      rtn.flags = SymbolFlagBits::kTriangle;
      rtn.vertices = {glm::vec2(1.0f, 0.0f),
                      glm::vec2(-1.0f, 1.0f),
                      glm::vec2(-1.0f, -1.0f),
                      glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kWedge:
      rtn.flags = SymbolFlagBits::kTriangle;
      rtn.vertices = {glm::vec2(0.0f, 1.0f),
                      glm::vec2(-0.25f, -1.0f),
                      glm::vec2(0.25f, -1.0f),
                      glm::vec2(0.0f, 1.0f)};
      break;
    case SymbolShapeType::kArrow:
      rtn.flags = SymbolFlagBits::kXSymmetry | SymbolFlagBits::kUseWindingNumberTest;
      rtn.vertices = {glm::vec2(0.0f, 1.0f),
                      glm::vec2(0.4f, 0.1f),
                      glm::vec2(0.15f, 0.1f),
                      glm::vec2(0.15f, -1.0f),
                      glm::vec2(0.0f, -1.0f)};
      break;
    case SymbolShapeType::kAirplane:
      rtn.flags = SymbolFlagBits::kXSymmetry | SymbolFlagBits::kUseWindingNumberTest;
      rtn.vertices = {glm::vec2(0.0f, 1.0f),
                      glm::vec2(0.06f, 0.96f),
                      glm::vec2(0.08f, 0.9f),
                      glm::vec2(0.1f, 0.8f),
                      glm::vec2(0.1f, 0.2f),
                      glm::vec2(1.0f, -0.2f),  // wing tip
                      glm::vec2(1.0f, -0.36f),
                      glm::vec2(0.1f, -0.2f),
                      glm::vec2(0.1f, -0.7f),
                      glm::vec2(0.4f, -0.9f),  // stabilizer
                      glm::vec2(0.38f, -0.98f),
                      glm::vec2(0.0f, -0.92f)};
      break;
    case SymbolShapeType::kCOUNT:
      CHECK(false);
  }
  rtn.segment_count = rtn.vertices.size() - 1;
  return rtn;
}

static bool g_symbols_defs_initialized = false;
static std::vector<uint32_t> g_symbol_flags;
static std::vector<uint32_t> g_segment_counts;
static std::vector<uint32_t> g_vert_offsets;
static std::vector<glm::vec2> g_symbol_verts;

void init_symbol_defs() {
  if (!g_symbols_defs_initialized) {
    auto num_symbol_types = static_cast<uint32_t>(SymbolShapeType::kCOUNT);
    g_symbol_flags.resize(num_symbol_types);
    g_segment_counts.resize(num_symbol_types);
    g_vert_offsets.resize(num_symbol_types);
    for (uint32_t type = 0; type < num_symbol_types; ++type) {
      auto def = get_symbol_def(static_cast<SymbolShapeType>(type));
      g_symbol_flags[type] = def.flags;
      g_segment_counts[type] = def.segment_count;
      g_vert_offsets[type] = g_symbol_verts.size();
      for (auto v : def.vertices) {
        g_symbol_verts.push_back(v);
      }
    }
    g_symbols_defs_initialized = true;
  }
}
}  // namespace

SymbolMark_Proc::SymbolMark_Proc(const JSONLocation& obj_loc, QueryRendererContext& ctx)
    : BaseMark(GeomType::kSymbols, ctx, obj_loc, DataOutputFormat::kRows, false)
    , shape_(this,
             "shape",
             QueryDataType::SYMBOL_SHAPE_ENUM,
             ctx,
             true,
             true,
             false,
             convertStringToSymbolShapeEnum)
    , x2_(this, "x2", ctx)
    , xc_(this, "xc", ctx)
    , y2_(this, "y2", ctx)
    , yc_(this, "yc", ctx)
    , width_(this, "width", ctx)
    , height_(this, "height", ctx)
    , angle_(this, "angle", ctx)
    , angle_unit_(this,
                  "angleUnit",
                  QueryDataType::ANGLE_UNIT_ENUM,
                  ctx,
                  false,
                  true,
                  false,
                  convertStringToAngleUnitEnum)
    , fill_color_(this, "fillColor", ctx)
    , fill_opacity_(this, "fillOpacity", ctx)
    , stroke_color_(this, "strokeColor", ctx, true, false)
    , stroke_width_(this, "strokeWidth", ctx)
    , stroke_opacity_(this, "strokeOpacity", ctx)
    ,

    pos_dim_types_({CoordinateType::kPrimary,
                    CoordinateType::kPrimary,
                    DimensionType::kValue,
                    DimensionType::kValue})
    , is_binned_heatmap_{false} {
  initPropertiesFromJSONObj(obj_loc, true, true);
  initTransformsFromJSONObj(obj_loc, getCoordProps());
  json_path_ = obj_loc.getPathRef();
  init_symbol_defs();
}

SymbolMark_Proc::~SymbolMark_Proc() {}

BaseRenderPropertyConstSet SymbolMark_Proc::getUsedProps() const {
  return used_props_const_;
}

void SymbolMark_Proc::initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                                const bool data_changed,
                                                const bool init) {
  RENDER_LOG_SCOPE() << " data_changed: " << data_changed << "  init: " << init;
  auto const prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  RUNTIME_EX_ASSERT(prop_loc.isValid(),
                    RapidJSONUtils::createJsonParseError(
                        obj_loc, "Mark objects must have a \"properties\" property."));

  auto const prev_path = properties_json_path_;
  properties_json_path_ = obj_loc.getPathRef();
  if (!ctx_.isJSONCacheUpToDate(prev_path, prop_loc) || data_changed || init) {
    RUNTIME_EX_ASSERT(prop_loc.isObject(),
                      RapidJSONUtils::createJsonParseError(
                          prop_loc, "Property must be a json object."));

    auto const obj_num_check = BaseMark::validateNumPropFunc(*this);
    auto const obj_color_check = BaseMark::validateColorPropFunc(*this);
    auto const obj_enum_check = BaseMark::validateEnumPropFunc(*this);
    auto const init_prop_func = [&](const JSONLocation& prop_loc,
                                    BaseRenderProperty* prop,
                                    ValidateFunc validate_type_func = nullptr,
                                    JSONParseCBFunc post_update_func = nullptr,
                                    JSONParseCBFunc post_data_update_func = nullptr,
                                    JSONParseCBFunc post_up_to_date_func = nullptr,
                                    JSONParseCBFunc post_empty_func =
                                        nullptr) -> JSONLocation {
      return BaseMark::initPropFromJSONObj(&ctx_,
                                           data_,
                                           data_changed,
                                           prop_loc,
                                           prop,
                                           properties_json_path_,
                                           validate_type_func,
                                           post_update_func,
                                           post_data_update_func,
                                           post_up_to_date_func,
                                           post_empty_func);
    };

    auto const pre_is_static_shape = isEnumExplicitlyDefined(shape_);
    auto pre_shape = static_cast<int>(SymbolShapeType::kCircle);
    if (pre_is_static_shape) {
      pre_shape = shape_.getUniformValue();
    }

    init_prop_func(
        prop_loc,
        &shape_,
        [](const std::string& prop_name, const JSONLocation& shape_loc) {
          RUNTIME_EX_ASSERT(shape_loc.isObject() || shape_loc.isInt() ||
                                shape_loc.isUint64() || shape_loc.isString(),
                            RapidJSONUtils::createJsonParseError(
                                shape_loc,
                                "\"" + prop_name +
                                    "\" symbol mark property must be a "
                                    "scale/data references or an enum "
                                    "value (i.e. an int or a string)"));
        },
        nullptr,
        nullptr,
        nullptr,
        [this](const JSONLocation&) {
          // set default shape to "square"
          shape_.initializeValue(static_cast<int>(SymbolShapeType::kSquare));
        });

    auto const is_curr_static_shape = isEnumExplicitlyDefined(shape_);
    if (pre_is_static_shape != is_curr_static_shape) {
      setShaderDirty();
    } else if (is_curr_static_shape) {
      auto const curr_shape = shape_.getUniformValue();
      auto const circle_val = static_cast<int>(SymbolShapeType::kCircle);
      if (curr_shape != pre_shape &&
          (curr_shape == circle_val || pre_shape == circle_val)) {
        setShaderDirty();
      }
    }

    init_prop_func(
        prop_loc,
        &x_,
        obj_num_check,
        [&](const JSONLocation&) {
          init_prop_func(
              prop_loc, &x2_, obj_num_check, nullptr, nullptr, nullptr, nullptr);
          xc_.clear();
        },
        nullptr,
        nullptr,
        [&](const JSONLocation&) {
          init_prop_func(
              prop_loc,
              &x2_,
              obj_num_check,
              [&](const JSONLocation&) { xc_.clear(); },
              nullptr,
              nullptr,
              [&](const JSONLocation&) {
                init_prop_func(
                    prop_loc,
                    &xc_,
                    obj_num_check,
                    nullptr,
                    nullptr,
                    nullptr,
                    [this, &prop_loc](const JSONLocation&) {
                      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                          prop_loc,
                          "An \"" + x_.getName() + "\", \"" + x2_.getName() +
                              "\", or \"" + xc_.getName() +
                              "\" mark property must exist for symbol marks."));
                    });
              });
        });

    init_prop_func(
        prop_loc,
        &y_,
        obj_num_check,
        [&](const JSONLocation&) {
          init_prop_func(
              prop_loc, &y2_, obj_num_check, nullptr, nullptr, nullptr, nullptr);
          yc_.clear();
        },
        nullptr,
        nullptr,
        [&](const JSONLocation&) {
          init_prop_func(
              prop_loc,
              &y2_,
              obj_num_check,
              [&](const JSONLocation&) { yc_.clear(); },
              nullptr,
              nullptr,
              [&](const JSONLocation&) {
                init_prop_func(
                    prop_loc,
                    &yc_,
                    obj_num_check,
                    nullptr,
                    nullptr,
                    nullptr,
                    [this, &prop_loc](const JSONLocation&) {
                      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                          prop_loc,
                          "An \"" + y_.getName() + "\", \"" + y2_.getName() +
                              "\", or \"" + yc_.getName() +
                              "\" mark property must exist for symbol marks."));
                    });
              });
        });

    if (!RapidJSONUtils::isValidPath(x_.getJsonPath()) ||
        !RapidJSONUtils::isValidPath(x2_.getJsonPath())) {
      init_prop_func(
          prop_loc,
          &width_,
          obj_num_check,
          nullptr,
          nullptr,
          nullptr,
          [this, &prop_loc](const JSONLocation&) {
            THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                prop_loc,
                "A \"" + width_.getName() +
                    "\" mark property must exist for symbol marks if either the \"" +
                    x_.getName() + "\" or \"" + x2_.getName() + "\" aren't defined."));
          });
    } else {
      width_.clear();
    }

    if (!RapidJSONUtils::isValidPath(y_.getJsonPath()) ||
        !RapidJSONUtils::isValidPath(y2_.getJsonPath())) {
      init_prop_func(
          prop_loc,
          &height_,
          obj_num_check,
          nullptr,
          nullptr,
          nullptr,
          [this, &prop_loc](const JSONLocation&) {
            THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                prop_loc,
                "A \"" + height_.getName() +
                    "\" mark property must exist for symbol marks if either the \"" +
                    y_.getName() + "\" or \"" + y2_.getName() + "\" aren't defined."));
          });
    } else {
      height_.clear();
    }

    bool prev_is_angle_enabled = doAngle();
    init_prop_func(prop_loc,
                   &angle_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) { angle_.initializeValue(0.0f); });

    bool do_angle = doAngle();
    if (do_angle != prev_is_angle_enabled) {
      setShaderDirty();
    }

    if (do_angle) {
      init_prop_func(prop_loc,
                     &angle_unit_,
                     obj_enum_check,
                     nullptr,
                     nullptr,
                     nullptr,
                     [this](const JSONLocation&) {
                       angle_unit_.initializeValue(static_cast<int>(AngleUnit::kDegrees));
                     });
    }
    auto pos_dim_types = getPosAndDimensionTypes(x_.getJsonPath(),
                                                 x2_.getJsonPath(),
                                                 xc_.getJsonPath(),
                                                 y_.getJsonPath(),
                                                 y2_.getJsonPath(),
                                                 yc_.getJsonPath());

    if (pos_dim_types != pos_dim_types_) {
      pos_dim_types_ = pos_dim_types;
      setShaderDirty();
    }

    const bool prev_is_fill_enabled = doFill();
    const bool prev_is_stroke_enabled = doStroke();

    auto const prev_fill_color_type = fill_color_.getColorType();
    init_prop_func(prop_loc,
                   &fill_color_,
                   obj_color_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) {
                     fill_color_.initializeValue(gfx::ColorUnion(0.0f, 0.0f, 0.0f, 1.0f));
                   });

    init_prop_func(prop_loc,
                   &opacity_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) { opacity_.initializeValue(1.0f); });

    init_prop_func(prop_loc,
                   &fill_opacity_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) { fill_opacity_.initializeValue(1.0f); });

    // validate the opacities with accumulation rendering
    // opacity/fillOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the fillColor
    // TODO(croot): use opacity as a weight when accumulating
    // TODO(scb): Boilerplate to move into scale builder validation
    auto const& fill_color_scale = fill_color_.getScaleReference();
    RUNTIME_EX_ASSERT(
        !fill_color_scale ||
            fill_color_scale->getAccumulatorType() == AccumulatorType::kUndefined ||
            (!opacity_.isDataDriven() && opacity_.getUniformValue() >= 1.0f &&
             !fill_opacity_.isDataDriven() && fill_opacity_.getUniformValue() >= 1.0f),
        RapidJSONUtils::createJsonParseError(
            prop_loc,
            "Color property \"" + fill_color_.getName() +
                "\" is referencing an accumulator scale. The \"" + opacity_.getName() +
                "\" and \"" + fill_opacity_.getName() +
                "\" properties need to be explicitly set to 1 (without a scale "
                "reference) or removed "
                "from the vega. Opacities < 1 are currently unsupported with "
                "accumulation rendering."));

    auto const is_fill_enabled = doFill();
    if (is_fill_enabled != prev_is_fill_enabled ||
        (is_fill_enabled && fill_color_.getColorType() != prev_fill_color_type)) {
      setShaderDirty();
    }

    auto const prev_stroke_color_type = stroke_color_.getColorType();
    init_prop_func(
        prop_loc,
        &stroke_color_,
        obj_color_check,
        nullptr,
        nullptr,
        nullptr,
        [this](const JSONLocation&) {
          stroke_color_.initializeValue(gfx::ColorUnion(1.0f, 1.0f, 1.0f, 1.0f));
        });

    init_prop_func(prop_loc,
                   &stroke_width_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) { stroke_width_.initializeValue(0); });

    init_prop_func(
        prop_loc,
        &stroke_opacity_,
        obj_num_check,
        nullptr,
        nullptr,
        nullptr,
        [this](const JSONLocation&) { stroke_opacity_.initializeValue(1.0f); });

    auto const is_stroke_enabled = doStroke();
    if (is_stroke_enabled != prev_is_stroke_enabled ||
        (is_stroke_enabled && stroke_color_.getColorType() != prev_stroke_color_type)) {
      setShaderDirty();
    }

    initIds(data_changed);

    BaseRenderPropertySet used_props = {&shape_,
                                        &x_,
                                        &x2_,
                                        &xc_,
                                        &y_,
                                        &y2_,
                                        &yc_,
                                        &width_,
                                        &height_,
                                        &opacity_,
                                        &fill_color_,
                                        &fill_opacity_,
                                        &stroke_color_,
                                        &stroke_width_,
                                        &stroke_opacity_};
    if (do_angle) {
      used_props.insert(&angle_);
      used_props.insert(&angle_unit_);
    }

    bool used_props_changed = used_props_ != used_props;
    if (used_props_changed) {
      used_props_ = std::move(used_props);
      used_props_const_.clear();
      used_props_const_.insert(used_props_.cbegin(), used_props_.cend());
    }

    if (init || data_changed || used_props_changed) {
      prop_buf_loc_state_.clear();
      updateProps(getUsedProps());
    }

    updateVisibility(is_fill_enabled || is_stroke_enabled);
  }
}

bool SymbolMark_Proc::doFill() {
  return (fill_color_.isDataDriven() || fill_color_.getUniformValue().opacity() > 0) &&
         (fill_opacity_.isDataDriven() || fill_opacity_.getUniformValue() > 0) &&
         (opacity_.isDataDriven() || opacity_.getUniformValue() > 0);
}

bool SymbolMark_Proc::doStroke() {
  return (stroke_width_.isDataDriven() || stroke_width_.getUniformValue() > 0) &&
         (stroke_color_.isDataDriven() ||
          stroke_color_.getUniformValue().opacity() > 0) &&
         (stroke_opacity_.isDataDriven() || stroke_opacity_.getUniformValue() > 0) &&
         (opacity_.isDataDriven() || opacity_.getUniformValue() > 0);
}

bool SymbolMark_Proc::doAngle() {
  return (angle_.isDataDriven() || angle_.getUniformValue() != 0);
}

void SymbolMark_Proc::updateIsBinnedHeatmap() {
  // Check if we're doing a binned heatmap query. We need to check for the rect_pixel_bin
  // and hex_pixel_bin functions in the query and verify that the width matches the mark
  // width. In these cases we need to ensure that mark edges align and change blending
  // mode to Max
  is_binned_heatmap_ = false;  // Assume false to allow early outs when possible
  if (width_.isDataDriven() || height_.isDataDriven()) {
    return;
  }
  auto sql_data = std::dynamic_pointer_cast<BaseQueryDataTableSQL>(data_);
  if (sql_data) {
    std::string sql_str = sql_data->getSqlQueryStr();
    // check if we're doing any type of pixel bin query
    std::regex pixel_bin_regex(
        "(?:rect_|reg_hex_(?:horiz_|vert_))?pixel_bin(?:_x|_y|_packed)?");
    if (std::regex_search(sql_str, pixel_bin_regex)) {
      // verify that width in query matches mark width
      std::regex val_regex("(?:\\d|\\.)+");
      std::smatch fn_match;
      std::smatch val_match;
      std::string search_str = sql_str;
      // hex bin (any)
      std::regex fn_regex(
          "reg_hex_(?:horiz_|vert_)pixel_bin(?:_x|_y|_packed)\\s*\\({1}(.*?,){6}");
      while (regex_search(search_str, fn_match, fn_regex)) {
        search_str = fn_match.suffix();
        if (regex_search(search_str, val_match, val_regex)) {
          if (std::stof(val_match[0]) != width_.getUniformValue()) {
            return;
          }
        }
        search_str = val_match.suffix();
        if (regex_search(search_str, val_match, val_regex)) {
          if (std::stof(val_match[0]) != height_.getUniformValue()) {
            return;
          }
        }
      }
      // rect bin packed
      search_str = sql_str;
      fn_regex = "rect_pixel_bin_packed\\s*\\({1}(.*?,){6}";
      while (regex_search(search_str, fn_match, fn_regex)) {
        search_str = fn_match.suffix();
        if (regex_search(search_str, val_match, val_regex)) {
          if (std::stof(val_match[0]) != width_.getUniformValue()) {
            return;
          }
        }
        search_str = val_match.suffix();
        if (regex_search(search_str, val_match, val_regex)) {
          if (std::stof(val_match[0]) != height_.getUniformValue()) {
            return;
          }
        }
      }
      // rect bin x
      search_str = sql_str;
      fn_regex = "rect_pixel_bin_x\\s*\\({1}(.*?,){3}";
      while (regex_search(search_str, fn_match, fn_regex)) {
        search_str = fn_match.suffix();
        if (regex_search(search_str, val_match, val_regex)) {
          if (std::stof(val_match[0]) != width_.getUniformValue()) {
            return;
          }
        }
      }
      // rect bin y
      search_str = sql_str;
      fn_regex = "rect_pixel_bin_y\\s*\\({1}(.*?,){3}";
      while (regex_search(search_str, fn_match, fn_regex)) {
        search_str = fn_match.suffix();
        if (regex_search(search_str, val_match, val_regex)) {
          if (std::stof(val_match[0]) != height_.getUniformValue()) {
            return;
          }
        }
      }
      // Doing a standard uni-variate pixel bin query
      is_binned_heatmap_ = true;
    }
  }
}

void SymbolMark_Proc::updateShader() {
  RENDER_LOG_SCOPE() << "building glsl shaders";

  updateIsBinnedHeatmap();

  auto& shader_mgr = ctx_.getShaderManager();
  auto do_angle = doAngle();
  ShaderManager::BuilderUqPtrVector builders;
  if (do_angle) {
    builders = shader_mgr.createBuilderVector({{"Marks/fastSymbolTemplate_passthru.vert"},
                                               {"Marks/fastSymbolTemplate.frag"},
                                               {"Marks/fastSymbolTemplate.geom"}});
  } else {
    builders = shader_mgr.createBuilderVector(
        {{"Marks/fastSymbolTemplate.vert"}, {"Marks/fastSymbolTemplate.frag"}});
  }

  builders[0]->replaceFirstTag("computeX",
                               std::to_string(static_cast<int>(pos_dim_types_.x_type)));
  builders[0]->replaceFirstTag("computeY",
                               std::to_string(static_cast<int>(pos_dim_types_.y_type)));
  builders[0]->replaceFirstTag(
      "computeWidth", std::to_string(static_cast<int>(pos_dim_types_.width_type)));
  builders[0]->replaceFirstTag(
      "computeHeight", std::to_string(static_cast<int>(pos_dim_types_.height_type)));

  BaseMark::setKeyInShaderBuilder(*builders[0]);

  // Set symbol definition vertex count
  builders[1]->replaceFirstTag("numSymbolVerts", std::to_string(g_symbol_verts.size()));
  // Set multisampling flag
  // controls use of gl_SamplePosition
  // creates a no-discard zone of 1 pixel from the edge to ensure no contributing samples
  // are also discarded
  builders[1]->replaceFirstTag("isMultiSampling",
                               std::to_string(needsMultisampleEnabled()));

  // Fragment shader needs to switch out fUV for gl_PointCoord when using geometry
  // shader billboards
  builders[1]->replaceFirstTag("usingGeomShader", std::to_string(do_angle));

  // Vertex / geometry shaders need to expand billboard by 0.1 pixels if rendering a
  // heatmap in order to avoid edge artifacts. This grows the symbol as well, it is
  // not inverse scaled
  builders[0]->replaceFirstTag("doHeatmapEdgePad", std::to_string(is_binned_heatmap_));

  // Insert geometry shader defines
  auto has_accumulator = fill_color_.hasAccumulator();
  if (do_angle) {
    // Insert accumIdx passthrough in the geometry shader for accumulation support
    builders[2]->replaceFirstTag("doAccumIndex", std::to_string(has_accumulator));
    // Heatmap pad
    builders[2]->replaceFirstTag("doHeatmapEdgePad", std::to_string(is_binned_heatmap_));
  }

  for (auto const* prop : prop_buf_loc_state_.vbo_props) {
    auto const& scale_ref = prop->getScaleReference();
    if (scale_ref != nullptr) {
      scale_ref->buildSubroutineBindings(*builders[0], "_" + prop->getName());
      scale_ref->buildSubroutineBindings(*builders[1], "_" + prop->getName());
      if (do_angle) {
        scale_ref->buildSubroutineBindings(*builders[2], "_" + prop->getName());
      }
    }
  }

  for (auto const* prop : prop_buf_loc_state_.uniform_props) {
    auto const& scale_ref = prop->getScaleReference();
    if (scale_ref != nullptr) {
      scale_ref->buildSubroutineBindings(*builders[0], "_" + prop->getName());
      scale_ref->buildSubroutineBindings(*builders[1], "_" + prop->getName());
      if (do_angle) {
        scale_ref->buildSubroutineBindings(*builders[2], "_" + prop->getName());
      }
    }
  }

  BaseMark::insertPropertyCodeInShaderBuilders(
      builders,
      used_props_const_,
      MarkProjectionShaderPolicy({&x_, &x2_, &xc_, &y_, &y2_, &yc_}));

  // color props in either vertex or geometry shader
  BaseMark::setColorConvertSubroutines(*builders[0], fill_color_);
  BaseMark::setColorConvertSubroutines(*builders[0], stroke_color_);

  // TODO(scb): add special handlers for stroke width < 1.0 which needs slightly
  // different antialiasing (stroke never fully covers pixel)
  bool do_fill = doFill();
  bool do_stroke = doStroke();

  auto& frag_builder = *builders[1];
  if (has_accumulator) {
    if (do_fill && do_stroke) {
      frag_builder.addSubroutineBinding(
          "maybeDiscardFunc", "maybeDiscardFillAndStroke", true);
    } else if (do_fill) {
      frag_builder.addSubroutineBinding("maybeDiscardFunc", "maybeDiscardFill", true);
    } else if (do_stroke) {
      frag_builder.addSubroutineBinding("maybeDiscardFunc", "maybeDiscardStroke", true);
    }
  } else {
    if (do_fill && do_stroke) {
      frag_builder.addSubroutineBinding(
          "mapDistanceToColor", "mapDistanceToColorFillAndStroke", true);
    } else if (do_fill) {
      frag_builder.addSubroutineBinding(
          "mapDistanceToColor", "mapDistanceToColorFill", true);
    } else if (do_stroke) {
      frag_builder.addSubroutineBinding(
          "mapDistanceToColor", "mapDistanceToColorStroke", true);
    }
  }

  ctx_.clearMarkShaders(*this);
  ctx_.buildMarkShaders(
      *this, MarkGpuResourceSlot::kFill, "SymbolMark Fill", std::move(builders));
  shader_dirty_ = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void SymbolMark_Proc::buildPipelineDescriptors() {
  if (!pipeline_descriptor_) {
    pipeline_descriptor_ = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(pipeline_descriptor_);
  }

  pipeline_descriptor_->setEnableMultisample(needsMultisampleEnabled());

  // TODO(scb): this is a fix for visible symbol boundaries when rendering binned queries
  // (for heatmaps). We switch to using GL_MAX for the blend equation, which prevents the
  // alpha channel from becoming too opaque and the color channel from becoming too bright
  // on the edges of symbols. This is actually only a problem when the symbol is not 100%
  // opaque OR if stroke is being used and not accounted for by the query parameters
  // (stroke grows the symbol beyond its width and height by a factor of strokeWidth*0.5)

  // NOTES:
  // 1/ In the case of bi- or multi-variate queries, where symbol size is also driven by a
  // data field, we need to use standard compositing, since visible overlap of the symbols
  // is expected, and should be captured properly. We also need to check if width and
  // height are constant values, but greater than the step factor specified in the
  // original query. This latter case would be very odd, but is also a case where symbol
  // overlap is expected.
  // 2/ TODO(scb): Having rendering method vary based on query type/parameters is quite
  // reasonable, but this feels very ad hoc. We should define a more explicit API for this
  // going forward.

  pipeline_descriptor_->setBlendEquation(is_binned_heatmap_ ? gfx::BlendEquation::kMax
                                                            : gfx::BlendEquation::kAdd);

  pipeline_descriptor_->setEnableProgramPointSize(!doAngle());
}

void SymbolMark_Proc::buildPipelines(PerGpuData& per_gpu_data) {
  CHECK(per_gpu_data.fill_primitive_assemblies.size());
  CHECK(per_gpu_data.fill_primitive_assemblies[0]);
  CHECK(per_gpu_data.fill_materials.size());
  CHECK(per_gpu_data.fill_materials[0]);

  per_gpu_data.destroyPipelines();
  per_gpu_data.pipelines.push_back(per_gpu_data.getResourceManager().createPipeline(
      "SymbolMark Fill",
      pipeline_descriptor_.get(),
      per_gpu_data.fill_materials[0].get(),
      per_gpu_data.fill_primitive_assemblies[0].get()));
  per_gpu_data.pipelines[0]->create(per_gpu_data.getRootPerGpuData().getCommonRenderPass(
      CommonRenderPassType::kAllAttachments, needsMultisampleEnabled()));
}

void SymbolMark_Proc::buildFillPrimitiveAssemblies(PerGpuData& gpu_data) {
  auto gpu_id = gpu_data.getGpuId();
  CHECK(!gpu_data.fill_materials.empty());

  gfx::PrimitiveAssemblyAttrInfo attr_info;
  int attr_count = 0;
  int vbo_size = 0;
  int prop_size = 0;
  for (auto const* prop : prop_buf_loc_state_.vbo_props) {
    if (!gpu_data.fill_materials[0]->hasVertexAttribute(prop->getName())) {
      continue;
    }
    attr_count++;
    prop_size = prop->size(gpu_id);
    if (attr_count == 1) {
      vbo_size = prop_size;
    } else {
      RUNTIME_EX_ASSERT(prop_size == vbo_size,
                        std::string(*this) +
                            ": Invalid symbol mark. The sizes of the vertex buffer "
                            "attributes do not match for gpuId " +
                            std::to_string(gpu_id) + ". " + std::to_string(vbo_size) +
                            "!=" + std::to_string(prop_size));
    }
    prop->addToPrimitiveAssemblyAttrInfo(gpu_id, attr_info);
  }

  gpu_data.fill_primitive_assemblies.clear();
  gpu_data.fill_primitive_assemblies.push_back(
      gpu_data.getResourceManager().createPrimitiveAssembly(
          "SymbolMark_Proc",
          gfx::PrimitiveTopology::kPointList,
          *gpu_data.fill_materials[0],
          attr_info));
}

void SymbolMark_Proc::setUniformAttributes(PerGpuData& mark_gpu_data) {
  RENDER_LOG_SCOPE();
  auto& active_material = *mark_gpu_data.fill_materials[0];
  auto viewport_width = ctx_.getWidth();
  auto viewport_height = ctx_.getHeight();

  active_material.clearResourceBindingCache();

  BaseMark::bindKeyPropUniformAttributes(active_material);

  if (hasProjection()) {
    active_material.setViewportAttributes(0, 0, viewport_width, viewport_height);
  }

  for (auto const* prop : prop_buf_loc_state_.vbo_props) {
    auto const& scale_ref = prop->getScaleReference();
    if (scale_ref != nullptr) {
      RENDER_LOG() << "binding VBO property: " << prop->getName();
      scale_ref->bindUniforms(active_material, "_" + prop->getName());
    }
  }

  for (auto const* prop : prop_buf_loc_state_.uniform_props) {
    auto const& scale_ref = prop->getScaleReference();
    if (scale_ref != nullptr) {
      scale_ref->bindUniforms(active_material, "_" + prop->getName());
    }

    prop->setUniformAttribute(active_material, prop->getName());
  }

  for (auto const* prop : prop_buf_loc_state_.decimal_props) {
    prop->setDecimalScaleUniformAttribute(active_material);
  }

  BaseMark::bindIDPropUniformAttributes(active_material);
  BaseMark::setProjectionUniformAttributes(active_material);

  active_material.setUniformAttribute("uSymbolFlags", g_symbol_flags);
  active_material.setUniformAttribute("uVertCounts", g_segment_counts);
  active_material.setUniformAttribute("uVertOffsets", g_vert_offsets);
  active_material.setUniformAttribute("uSymbolVerts", g_symbol_verts);

  float pivotx = (pos_dim_types_.x_type == CoordinateType::kCenter ? 0.0f : 0.5f);
  float pivoty = (pos_dim_types_.y_type == CoordinateType::kCenter ? 0.0f : 0.5f);

  active_material.setUniformAttribute("uVPmatrix",
                                      ctx_.getViewProjMatrix().getDataArrayRef());
  active_material.setUniformAttribute("uPivotx", pivotx);
  active_material.setUniformAttribute("uPivoty", pivoty);

  if (doAngle()) {
    active_material.setUniformAttribute("uInvViewportWidth",
                                        1.0f / (float)viewport_width);
    active_material.setUniformAttribute("uInvViewportHeight",
                                        1.0f / (float)viewport_height);
    if (!angle_.isDataDriven()) {
      float angle = -angle_.getUniformValue();
      if (angle_unit_.getUniformValue() == static_cast<int>(AngleUnit::kDegrees)) {
        angle = angle * 3.14159265359f / 180.0f;
      }
      active_material.setUniformAttribute("uSinAngle", std::sin(angle));
      active_material.setUniformAttribute("uCosAngle", std::cos(angle));
    }
  }
}

void SymbolMark_Proc::updateRenderPropertyGpuResources(
    const std::vector<GpuId>& add_gpus,
    const std::vector<GpuId>& remove_gpus) {
  for (auto const& prop : used_props_) {
    prop->initGpuResources(add_gpus, remove_gpus);
  }
}

bool SymbolMark_Proc::draw(const gfx::DeviceContext& device_ctx,
                           const PerGpuData& mark_gpu_data,
                           gfx::Framebuffer& framebuffer,
                           const int accumulator_index) {
  RENDER_LOG_SCOPE_P(device_ctx.getGpuId());
  // NOTE: shader should have been updated before calling this

  auto const& root_gpu_data = mark_gpu_data.getRootPerGpuData();
  auto& primitive_assembly = mark_gpu_data.fill_primitive_assemblies[0];
  mark_gpu_data.fill_materials[0]->updateDescriptorSets();

  auto& render_pass = selectDrawRenderPass(root_gpu_data, accumulator_index);

  root_gpu_data.getCommandList()
      .pushLabel("Symbol proc draw")
      .beginRenderPass(render_pass, framebuffer)
      .drawVertices(*mark_gpu_data.pipelines[0],
                    *primitive_assembly->getVertexBuffer(),
                    primitive_assembly->numVertices(),
                    primitive_assembly->getVertexBufferOffsetBytes())
      .endRenderPass()
      .popLabel()
      .flush("SymbolMark_Proc draw", gfx::CommandList::SubmitType::kImmediateReturn);

  return true;
}

std::vector<BaseMark::CoordAttrInfo2d> SymbolMark_Proc::getCoordProps() const {
  std::vector<CoordAttrInfo2d> rtn;
  rtn.emplace_back(getPropFromCoordType(pos_dim_types_.x_type, x_, x2_, xc_),
                   getPropFromCoordType(pos_dim_types_.y_type, y_, y2_, yc_));

  if (pos_dim_types_.width_type == DimensionType::kCoords ||
      pos_dim_types_.height_type == DimensionType::kCoords) {
    rtn.emplace_back(&x2_, &y2_);
  }

  return rtn;
}

SymbolMark_Proc::operator std::string() const {
  return "SymbolMark_Proc " + std::string(ctx_.getRenderSessionKey());
}

}  // namespace QueryRenderer
