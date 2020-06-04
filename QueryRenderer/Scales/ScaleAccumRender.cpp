#include "QueryRenderer/Scales/ScaleAccumRender.h"

#include <limits>

#include <boost/algorithm/string/join.hpp>
#include <boost/algorithm/string/replace.hpp>

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"
#include "QueryRenderer/Rendering/QueryRenderCompositor.h"
#include "QueryRenderer/Scales/BaseScale.h"
#include "QueryRenderer/Scales/BaseScaleRef.h"
#include "QueryRenderer/Scales/Utils.h"
#include "QueryRenderer/Utils/StringUtils.h"
#include "Shared/scope.h"

namespace QueryRenderer {

using ::gfx::DeviceContext;
using ::gfx::Framebuffer;
using ::gfx::ShaderManager;
using ::gfx::ShaderStage;
using ::gfx::Texture2d;
using ::gfx::Texture2dArray;
using ::gfx::TypeGLSLShPtr;
using ::gfx::GL::OpenGLContext;

// TODO(croot): may need to templatize this when floating-pt
// atomics are supported
struct RenderAccumStats {
  unsigned int min{0};
  unsigned int max{0};
  unsigned int count{0};
  unsigned int numpixels{0};
  unsigned int sqdiffsum{0};
  double avg{0};
  double variance{0};
  double stddev{0};

  RenderAccumStats() = default;
  RenderAccumStats(const std::array<unsigned int, 5>& statsarray)
      : min{statsarray[0]}
      , max{statsarray[1]}
      , count{statsarray[2]}
      , numpixels{statsarray[3]}
      , sqdiffsum{statsarray[4]}
      , avg{numpixels > 0 ? double(count) / double(numpixels) : 0}
      , variance{numpixels > 0 ? double(sqdiffsum) / double(numpixels) : 0}
      , stddev{std::sqrt(variance)} {}
};

TypeGLSLShPtr get_percent_type_GLSL(const AnyDataType* pct_cat_val_ptr) {
  if (pct_cat_val_ptr) {
    switch (pct_cat_val_ptr->getType()) {
      case QueryDataType::UINT:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::UINT>::type>::getTypeGLSLPtr();
        break;
      case QueryDataType::INT:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::INT>::type>::getTypeGLSLPtr();
        break;
      case QueryDataType::FLOAT:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::FLOAT>::type>::getTypeGLSLPtr();
        break;
      case QueryDataType::DOUBLE:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::DOUBLE>::type>::getTypeGLSLPtr();
        break;
      case QueryDataType::UINT64:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::UINT64>::type>::getTypeGLSLPtr();
        break;
      case QueryDataType::INT64:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::INT64>::type>::getTypeGLSLPtr();
        break;
      default:
        THROW_RUNTIME_EX("A percent accumulation scale with a category value of type " +
                         to_string(pct_cat_val_ptr->getType()) + " is not supported.");
    }
  }
  return nullptr;
}

// TODO(scb): max_textures seems quite arbitrary, and needs to handled at a higher level
// in conjunction with device introspection.
const uint32_t ScaleAccumRender::max_textures = 30;

uint32_t ScaleAccumRender::convertNumTexturesToNumVals(const uint32_t num_textures,
                                                       const AccumulatorType accum_type) {
  RUNTIME_EX_ASSERT(
      accum_type != AccumulatorType::kDensity && accum_type != AccumulatorType::kPct,
      "Cannot determine the number of accumulator values from a density/pct accumulator "
      "type.");
  return num_textures * 2;
}

std::string ScaleAccumRender::getScaleShaderTemplateOverride() const {
  if (accumulator_type_ == AccumulatorType::kPct) {
    return std::string("Scales/accumulatorScalePct_1stPass.vert");
  } else {
    return std::string();
  }
}

ScaleShaderUpdateFlags ScaleAccumRender::updateScaleShaderBuilder(
    const BaseScaleRef* scale_ref,
    gfx::ShaderManager::Builder& builder) const {
  ScaleShaderUpdateFlags rtn = ScaleShaderUpdateFlags::kNone;
  if (accumulator_type_ == AccumulatorType::kPct) {
    bool use_ref_pct_cat =
        (scale_ref != nullptr) && (scale_ref->getPctCatValPtr() != nullptr);
    const auto pct_cat_val_ptr =
        use_ref_pct_cat ? scale_ref->getPctCatValPtr() : pct_cat_val_ptr_.get();
    const auto pct_margin_val_ptr =
        use_ref_pct_cat ? scale_ref->getPctMarginValPtr() : pct_margin_val_ptr_.get();

    CHECK(pct_cat_val_ptr && (!pct_margin_val_ptr || (pct_cat_val_ptr->getType() ==
                                                      pct_margin_val_ptr->getType())));

    auto type_gl = get_percent_type_GLSL(pct_cat_val_ptr);
    builder.replaceFirstTag("domainType", type_gl->declString());
    builder.replaceAllTags("domainTypeEnum", type_gl->enumString());
    rtn |= (ScaleShaderUpdateFlags::kDomain | ScaleShaderUpdateFlags::kNumDomains |
            ScaleShaderUpdateFlags::kNumRanges);
  }
  return rtn;
}

template <typename T>
static void bind_percent_uniforms(gfx::Material& material,
                                  const std::string& cat_uniform_name,
                                  const std::string& margin_uniform_name,
                                  const AnyDataType* pct_cat_val_ptr,
                                  const AnyDataType* pct_margin_val_ptr) {
  material.setUniformAttribute<T>(cat_uniform_name, pct_cat_val_ptr->getVal<T>());
  material.setUniformAttribute<T>(
      margin_uniform_name, pct_margin_val_ptr ? pct_margin_val_ptr->getVal<T>() : (T)0);
}

void ScaleAccumRender::bindPercentUniforms(gfx::Material& material,
                                           const std::string& extra_suffix,
                                           const AnyDataType* pct_cat_val_ptr,
                                           const AnyDataType* pct_margin_val_ptr) {
  CHECK(pct_cat_val_ptr && (!pct_margin_val_ptr ||
                            pct_cat_val_ptr->getType() == pct_margin_val_ptr->getType()));
  auto category_name = getPercentCategoryUniformName() + extra_suffix;
  auto margin_name = getPercentMarginUniformName() + extra_suffix;

  switch (pct_cat_val_ptr->getType()) {
    case QueryDataType::UINT:
      bind_percent_uniforms<QueryDataTypeSelector<QueryDataType::UINT>::type>(
          material, category_name, margin_name, pct_cat_val_ptr, pct_margin_val_ptr);
      break;
    case QueryDataType::INT:
      bind_percent_uniforms<QueryDataTypeSelector<QueryDataType::INT>::type>(
          material, category_name, margin_name, pct_cat_val_ptr, pct_margin_val_ptr);
      break;
    case QueryDataType::FLOAT:
      bind_percent_uniforms<QueryDataTypeSelector<QueryDataType::FLOAT>::type>(
          material, category_name, margin_name, pct_cat_val_ptr, pct_margin_val_ptr);
      break;
    case QueryDataType::DOUBLE:
      bind_percent_uniforms<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>(
          material, category_name, margin_name, pct_cat_val_ptr, pct_margin_val_ptr);
      break;
    case QueryDataType::UINT64:
      bind_percent_uniforms<QueryDataTypeSelector<QueryDataType::UINT64>::type>(
          material, category_name, margin_name, pct_cat_val_ptr, pct_margin_val_ptr);
      break;
    case QueryDataType::INT64:
      bind_percent_uniforms<QueryDataTypeSelector<QueryDataType::INT64>::type>(
          material, category_name, margin_name, pct_cat_val_ptr, pct_margin_val_ptr);
      break;
    default:
      THROW_RUNTIME_EX("A percent accumulation scale with a category value of type " +
                       to_string(pct_cat_val_ptr->getType()) +
                       " is not supported. Cannot bind attributes.");
  }
}

class ScaleAccumRender::PerGpuData : public BasePerGpuData {
 public:
  std::vector<Texture2d*> accumulator_texture_array;
  gfx::MaterialUqPtr accum_2nd_pass_material_single;
  gfx::MaterialUqPtr accum_2nd_pass_material_array;

  gfx::resource_ptr<gfx::Pipeline> pipelines[3][2];

  explicit PerGpuData(RootPerGpuData& root_data) : BasePerGpuData(root_data) {}
};

ScaleAccumRender::ScaleAccumRender(BaseScale& parent_scale,
                                   QueryRendererContext& render_context)
    : parent_scale_{parent_scale}
    , accumulator_type_{AccumulatorType::kUndefined}
    , render_context_{render_context}
    , type_changed_{false}
    , scale_props_changed_{false}
    , num_values_{0}
    , num_values_changed_{false}
    , num_textures_changed_{false}
    , is_shader_dirty_{false}
    , num_min_std_dev_{0}
    , min_density_{0}
    , do_find_min_density_{false}
    , num_max_std_dev_{0}
    , max_density_{0}
    , do_find_max_density_{false}
    , do_find_std_dev_{false}
    , pct_accum_changed_{false}
    , just_built_{false} {}

ScaleAccumRender::~ScaleAccumRender() {
  clearResources();
  destroyPipelines();
  per_gpu_data_map_.clear();
  render_context_.removeAccumulatorScale(parent_scale_.getName());
}

ScaleAccumRender::PerGpuData& ScaleAccumRender::getGpuData(GpuId gpu_id) {
  auto itr = per_gpu_data_map_.find(gpu_id);
  CHECK(itr != per_gpu_data_map_.end()) << "GpuId: " << gpu_id;
  return itr->second;
}

bool ScaleAccumRender::supportsDomainCoercion() const {
  return (accumulator_type_ != AccumulatorType::kDensity) &&
         (accumulator_type_ != AccumulatorType::kPct);
}

bool ScaleAccumRender::supportsCustomNullValue() const {
  return (accumulator_type_ != AccumulatorType::kDensity) &&
         (accumulator_type_ != AccumulatorType::kPct);
}

bool ScaleAccumRender::updateFromJSONObj(const JSONLocation& json_loc) {
  // NOTE: obj should be a JSON object by the time it reaches here
  CHECK(json_loc.isValid() && json_loc.isObject())
      << RapidJSONUtils::getPointerPath(json_loc.getPathRef());

  auto type = getScaleAccumulatorTypeFromJSONObj(json_loc);

  CHECK(type != AccumulatorType::kUndefined);

  bool density_accum_changed = false;
  if (type == AccumulatorType::kDensity) {
    bool orig_find_min_density = do_find_min_density_;
    bool orig_find_max_density = do_find_max_density_;
    bool orig_find_std_dev = do_find_std_dev_;

    do_find_std_dev_ = false;
    num_min_std_dev_ = 0;
    num_max_std_dev_ = 0;

    auto density_validator = [](const JSONLocation& json_loc,
                                const char property_name[],
                                uint32_t& density_val,
                                uint8_t& stddev_num,
                                bool& auto_find_density,
                                const std::array<std::string, 3>& valid_strs) {
      constexpr int kMaxIdx = 0;
      constexpr int kStdIdx1 = 1;
      constexpr int kStdIdx2 = 2;
      constexpr char kStdStr1[] = "1st";
      constexpr char kStdStr2[] = "2nd";

      bool use_std_dev = false;
      const auto density_loc = json_loc.getMember(property_name);
      RUNTIME_EX_ASSERT(
          density_loc.isValid(),
          RapidJSONUtils::createJsonParseError(
              json_loc,
              "A \"" + std::string(property_name) +
                  "\" attribute is required for density-based accumulations"));

      const auto item_type = RapidJSONUtils::getDataTypeFromJSONObj(density_loc, true);
      RUNTIME_EX_ASSERT(
          item_type == QueryDataType::UINT || item_type == QueryDataType::INT ||
              item_type == QueryDataType::STRING,
          RapidJSONUtils::createJsonParseError(
              density_loc,
              "Property must be an integer or one of the following strings: " +
                  boost::algorithm::join(valid_strs, ", ") + "."));

      if (item_type == QueryDataType::STRING) {
        const auto val = makeLowerCase(density_loc.getString());
        RUNTIME_EX_ASSERT(
            val == makeLowerCase(valid_strs[kMaxIdx]) ||
                (use_std_dev = (val == makeLowerCase(valid_strs[kStdIdx1]))) ||
                (use_std_dev = (val == makeLowerCase(valid_strs[kStdIdx2]))),
            RapidJSONUtils::createJsonParseError(
                density_loc,
                "Property must be an integer or one of the following strings: " +
                    boost::algorithm::join(valid_strs, ", ") + "."));

        auto_find_density = true;
        if (use_std_dev) {
          if (val.find(kStdStr1) != std::string::npos) {
            stddev_num = 1;
          } else if (val.find(kStdStr2) != std::string::npos) {
            stddev_num = 2;
          } else {
            CHECK(false) << val;
          }
        }
      } else if (item_type == QueryDataType::INT) {
        RUNTIME_EX_ASSERT(density_loc.getInt() >= 0,
                          RapidJSONUtils::createJsonParseError(
                              density_loc, "Property must be an integer > 0."));
        density_val = static_cast<uint32_t>(density_loc.getInt());
      } else {
        density_val = static_cast<uint32_t>(density_loc.getUint());
      }
      return use_std_dev;
    };

    do_find_std_dev_ = density_validator(json_loc,
                                         JSONSchema_v1::Scales::kDensityMaxProp,
                                         max_density_,
                                         num_max_std_dev_,
                                         do_find_max_density_,
                                         {"max", "1stStdDev", "2ndStdDev"});

    do_find_std_dev_ = density_validator(json_loc,
                                         JSONSchema_v1::Scales::kDensityMinProp,
                                         min_density_,
                                         num_min_std_dev_,
                                         do_find_min_density_,
                                         {"min", "-1stStdDev", "-2ndStdDev"}) ||
                       do_find_std_dev_;

    density_accum_changed = (orig_find_min_density != do_find_min_density_) ||
                            (orig_find_max_density != do_find_max_density_) ||
                            (orig_find_std_dev != do_find_std_dev_);

    if (density_accum_changed) {
      setFindDensityExtentsChanged();
    }
  } else if (type == AccumulatorType::kPct) {
    const auto pctcat_loc = json_loc.getMember(JSONSchema_v1::Scales::kPctCatProp);
    RUNTIME_EX_ASSERT(pctcat_loc.isValid(),
                      RapidJSONUtils::createJsonParseError(
                          json_loc,
                          "A \"" + std::string(JSONSchema_v1::Scales::kPctCatProp) +
                              "\" attribute is missing which is required for "
                              "percent-based accumulations"));

    if (!pct_cat_val_ptr_) {
      pct_cat_val_ptr_ = std::make_unique<AnyDataType>();
    }
    const auto num_pct_cat_val = RapidJSONUtils::getAnyDataFromJSONObj(pctcat_loc, true);
    if (num_pct_cat_val != (*pct_cat_val_ptr_)) {
      pct_accum_changed_ = true;
      (*pct_cat_val_ptr_) = num_pct_cat_val;
    }
    const auto pct_cat_type = pct_cat_val_ptr_->getType();
    JSONLocation pctmargin_loc;
    if (isArithmeticQueryDataType(pct_cat_type) &&
        (pctmargin_loc = json_loc.getMember(JSONSchema_v1::Scales::kPctCatMarginProp))
            .isValid()) {
      RUNTIME_EX_ASSERT(
          pctmargin_loc.isNumber(),
          RapidJSONUtils::createJsonParseError(
              pctmargin_loc,
              "Property must be a numeric value for percent-based accumulations"));

      if (!pct_margin_val_ptr_) {
        pct_margin_val_ptr_ = std::make_unique<AnyDataType>();
      }
      const auto new_pct_margin =
          RapidJSONUtils::getAnyDataFromJSONObj(pctmargin_loc, false);
      if (new_pct_margin != (*pct_margin_val_ptr_)) {
        pct_accum_changed_ = true;
        (*pct_margin_val_ptr_) = new_pct_margin;
      }
      auto main_type = RapidJSONUtils::getHigherPriorityDataType(*pct_cat_val_ptr_,
                                                                 *pct_margin_val_ptr_);
      if (main_type != pct_cat_type) {
        pct_accum_changed_ = true;
        pct_cat_val_ptr_->convertToType(main_type);
      }

      if (main_type != pct_margin_val_ptr_->getType()) {
        pct_accum_changed_ = true;
        pct_margin_val_ptr_->convertToType(main_type);
      }
    } else {
      if (pct_margin_val_ptr_) {
        pct_accum_changed_ = true;
      }
      pct_margin_val_ptr_.reset();
    }
  }

  RUNTIME_EX_ASSERT(
      (parent_scale_.getValidAccumTypeMask() & type) != AccumulatorType::kUndefined,
      RapidJSONUtils::createJsonParseError(
          json_loc,
          "Scale of type " + to_string(accumulator_type_) +
              " does not support an accumulator of type " + to_string(type) + "."));

  if (type != AccumulatorType::kPct) {
    pct_cat_val_ptr_.reset();
    pct_margin_val_ptr_.reset();
    pct_accum_changed_ = (accumulator_type_ == AccumulatorType::kPct);
  } else if (type != AccumulatorType::kDensity) {
    accum_stats_.reset();
  }

  CHECK_EQ(type_changed_, false);
  if (type != accumulator_type_) {
    setTypeChanged();
    accumulator_type_ = type;
  }

  return type_changed_ || pct_accum_changed_;
}

void ScaleAccumRender::postScaleUpdateFromJSONObj(const bool scale_props_changed) {
  if (scale_props_changed) {
    setScalePropsChanged();
  }
  setNumVals(parent_scale_.getNumValuesForAccumulation());
}

void ScaleAccumRender::resetChangedFlags() {
  type_changed_ = false;
  scale_props_changed_ = false;
  num_values_changed_ = false;
  num_textures_changed_ = false;
  pct_accum_changed_ = false;
}

void ScaleAccumRender::toJSON(rapidjson::Value& obj,
                              rapidjson::Document::AllocatorType& allocator) const {
  obj.AddMember("accumulator",
                RapidJSONUtils::valToJSON(to_string(accumulator_type_), allocator),
                allocator);
  switch (accumulator_type_) {
    case AccumulatorType::kPct: {
      rapidjson::Value pct;
      if (pct_cat_val_ptr_) {
        pct = RapidJSONUtils::valToJSON(*pct_cat_val_ptr_, allocator);
      } else {
        pct = rapidjson::Value("undefined");
      }
      obj.AddMember("pctCategory", pct, allocator);
      if (pct_margin_val_ptr_) {
        obj.AddMember("pctCategoryMargin",
                      RapidJSONUtils::valToJSON(*pct_margin_val_ptr_, allocator),
                      allocator);
      }
      break;
    }
    case AccumulatorType::kDensity: {
      rapidjson::Value densityv;
      if (!do_find_min_density_) {
        densityv = min_density_;
      } else {
        if (accum_stats_) {
          if (num_min_std_dev_) {
            densityv =
                std::max(double(accum_stats_->min),
                         accum_stats_->avg - num_min_std_dev_ * accum_stats_->stddev);
          } else {
            densityv = accum_stats_->min;
          }
        } else {
          densityv = "undefined";
        }
      }
      obj.AddMember("minDensityCnt", densityv, allocator);
      // TODO(croot): make sure this doesn't mess up the min value added above
      if (!do_find_max_density_) {
        densityv = max_density_;
      } else {
        if (accum_stats_) {
          if (num_max_std_dev_) {
            densityv =
                std::min(double(accum_stats_->max),
                         accum_stats_->avg + num_max_std_dev_ * accum_stats_->stddev);
          } else {
            densityv = accum_stats_->max;
          }
        } else {
          densityv = "undefined";
        }
      }
      obj.AddMember("maxDensityCnt", densityv, allocator);
      break;
    }
    case AccumulatorType::kMin:
    case AccumulatorType::kMax:
    case AccumulatorType::kBlend:
    case AccumulatorType::kUndefined:
    case AccumulatorType::kAll:
      // noop
      break;
  }
}

//
// PctAccum
//
TypeGLSLShPtr ScaleAccumRender::getPercentTypeGLSL() const {
  return get_percent_type_GLSL(pct_cat_val_ptr_.get());
}
const AnyDataType* ScaleAccumRender::getPercentCategoryVal() const {
  return pct_cat_val_ptr_.get();
}
const AnyDataType* ScaleAccumRender::getPercentMargin() const {
  return pct_margin_val_ptr_.get();
}
std::string ScaleAccumRender::getPercentCategoryUniformName() const {
  return "uPctVal_" + parent_scale_.getName();
}
std::string ScaleAccumRender::getPercentMarginUniformName() const {
  return "uPctMargin_" + parent_scale_.getName();
}

//
// Values and Textures
//
namespace {
size_t convertNumValsToNumTextures(const size_t num_vals, const AccumulatorType type) {
  switch (type) {
    case AccumulatorType::kDensity:
      return 1;
    case AccumulatorType::kPct:
      return 2;
    case AccumulatorType::kBlend:
    case AccumulatorType::kMin:
    case AccumulatorType::kMax:
      return (num_vals + 1) / 2;
    case AccumulatorType::kUndefined:
      return 0;
    case AccumulatorType::kAll:
      CHECK(false);
  }
  return 0;
}
}  // namespace

void ScaleAccumRender::setNumVals(const uint32_t num_vals) {
  RUNTIME_EX_ASSERT(num_vals > 0, toString() + ", need to have at least 1 accumulator.");
  if (num_vals != num_values_) {
    setNumValsChanged();

    size_t new_num_textures = convertNumValsToNumTextures(num_values_, accumulator_type_);
    RUNTIME_EX_ASSERT(new_num_textures <= max_textures,
                      toString() +
                          " There are too many accumulator values to do a render-based "
                          "accumation as it requires too many textures. There are " +
                          std::to_string(num_vals) +
                          " values requested for accumulation requiring " +
                          std::to_string(new_num_textures) + " but there's a limit of " +
                          std::to_string(max_textures) + " textures");
    num_values_ = num_vals;
    num_textures_changed_ = (num_textures_ != new_num_textures);
    num_textures_ = new_num_textures;
  }
}

//
// Uniforms
//
void ScaleAccumRender::bindUniforms(gfx::Material& material,
                                    const std::string& extra_suffix,
                                    const AnyDataType* pct_cat_val_ptr,
                                    const AnyDataType* pct_margin_val_ptr) {
  auto& gpu_data = getGpuData(material.getDeviceContext().getGpuId());
  material.setImageLoadStoreAttribute("inTxPixelCounter",
                                      gpu_data.accumulator_texture_array);

  // TODO(croot): Do we need to be concerned about the possibility of
  // the pct data being overridden?

  // FIXME(scb): Find a better way to handle these Percent specializations, which are
  // scattered everywhere. It *might* be worth subclassing ScaleAccumRenderer, but I
  // don't think that captures all the dependencies across the renderer.
  if (accumulator_type_ == AccumulatorType::kPct) {
    bindPercentUniforms(
        material,
        extra_suffix,
        pct_cat_val_ptr != nullptr ? pct_cat_val_ptr : pct_cat_val_ptr_.get(),
        pct_margin_val_ptr != nullptr ? pct_margin_val_ptr : pct_margin_val_ptr_.get());
  }
}

//
// Subroutines
//
std::string ScaleAccumRender::getSubroutineName() const {
  // TODO(croot): should we verify that subroutines of the
  // same name don't exist? I'm choosing not to as I'm
  // assuming the shader compilation would fail if there are two
  // subroutines of the same name.
  switch (accumulator_type_) {
    case AccumulatorType::kMin:
    case AccumulatorType::kMax:
    case AccumulatorType::kBlend:
      return std::string("minMaxBlendAccumulate");
      break;
    case AccumulatorType::kDensity:
      return std::string("densityAccumulate");
      break;
    case AccumulatorType::kPct: {
      return std::string("pctAccumulate");
      break;
    }
    default:
      THROW_RUNTIME_EX("Accumulator type " + to_string(accumulator_type_) +
                       " is not currently supported for mark rendering.");
      break;
  }
  return std::string();
}

//
// Rendering
//

// Get the number of textures to use per-gpu in the first pass rendering.
uint32_t ScaleAccumRender::getNumTextures() {
  return convertNumValsToNumTextures(num_values_, accumulator_type_);
}

std::string ScaleAccumRender::get1stPassFragSource(ShaderManager::Builder& builder) {
  // TODO(scb): make this work through the builder
  std::string frag_source = render_context_.getShaderManager().getTemplate(
      "Scales/accumulatorScale_1stPass.frag");

  builder.makeTag("name");
  boost::replace_all(frag_source, builder.makeTag("name"), parent_scale_.getName());
  boost::replace_all(
      frag_source, builder.makeTag("numAccumTextures"), std::to_string(getNumTextures()));

  return frag_source;
}

void ScaleAccumRender::preRender(const GpuId& gpu_id) {
  auto& gpu_data = getGpuData(gpu_id);
  CHECK_EQ(gpu_data.accumulator_texture_array.size(), 0u) << "GpuId: " << gpu_id;
  gpu_data.accumulator_texture_array = gpu_data.getAccumTxPool().acquireAccumTextures(
      render_context_.getWidth(), render_context_.getHeight(), getNumTextures());
}

void ScaleAccumRender::postRender(const GpuId& gpu_id) {
  auto& gpu_data = getGpuData(gpu_id);
  gpu_data.getAccumTxPool().releaseAccumTextures(gpu_data.accumulator_texture_array);
  gpu_data.accumulator_texture_array.clear();
}

RenderAccumStats ScaleAccumRender::runExtentsPass(
    const gfx::DeviceContext& device_context,
    const AccumExtentsMaterials& materials,
    Texture2d* extent_texture,
    const Texture2d* texture,
    const Texture2dArray* texture_array,
    bool do_calc_std_dev,
    const uint32_t width,
    const uint32_t height) {
  auto gl_context = OpenGLContext::getGLFromDevice(device_context);

  auto gpu_id = device_context.getGpuId();
  auto& gpu_data = getGpuData(gpu_id);

  {
    // flushing to make sure all commands from the previous passes are complete
    // to ensure that the accumulation buffers are updated properly
    gl_context->flush();

    ScopeGuard reset_pipeline = [&] { gl_context->unbindPipeline(); };

    static constexpr std::array<uint32_t, 6> init_extents(
        {std::numeric_limits<uint32_t>::max(),
         std::numeric_limits<uint32_t>::min(),
         0,
         0,
         0,
         0});

    extent_texture->setPixels(5, 1, gfx::PixelFormat::kR32UI, init_extents.data());

    if (texture) {
      materials.textureExtents->setImageLoadStoreAttribute("inExtents", *extent_texture);
      materials.textureExtents->setSamplerAttribute("inTxPixelCounter", *texture);
      gl_context->bindPipeline(*gpu_data.pipelines[kExtents][kSingle]);
    } else if (texture_array) {
      materials.textureArrayExtents->setImageLoadStoreAttribute("inExtents",
                                                                *extent_texture);
      materials.textureArrayExtents->setSamplerAttribute("inTxArrayPixelCounter",
                                                         *texture_array);
      gl_context->bindPipeline(*gpu_data.pipelines[kExtents][kArray]);
    }

    gl_context->drawFullscreenQuad();
  }

  if (do_calc_std_dev) {
    // flushing to make sure all commands from the above extents pass complete
    // as we're using the extents texture here.
    gl_context->flush();

    ScopeGuard reset_pipeline = [&] { gl_context->unbindPipeline(); };

    if (texture) {
      materials.textureStdDev->setImageLoadStoreAttribute("inExtents", *extent_texture);
      materials.textureStdDev->setSamplerAttribute("inTxPixelCounter", *texture);
      gl_context->bindPipeline(*gpu_data.pipelines[kStdDev][kSingle]);
    } else if (texture_array) {
      materials.textureArrayStdDev->setImageLoadStoreAttribute("inExtents",
                                                               *extent_texture);
      materials.textureArrayStdDev->setSamplerAttribute("inTxArrayPixelCounter",
                                                        *texture_array);
      gl_context->bindPipeline(*gpu_data.pipelines[kStdDev][kArray]);
    }

    gl_context->drawFullscreenQuad();
  }

  std::array<unsigned int, 5> extents({0, 0, 0, 0, 0});
  extent_texture->getPixels(5,
                            1,
                            gfx::PixelFormat::kR32UI,
                            extents.data(),
                            sizeof(unsigned int) * extents.size());
  RenderAccumStats stats(extents);

#if 0
  std::cerr << "CROOT - the extents - min: " << stats.min << ", max: " << stats.max << ", allCnt: " << stats.count
            << ", numAccumPixels: " << stats.numpixels << ", mean: " << stats.avg << ", stdDev cnt: " << stats.sqdiffsum
            << ", variance: " << stats.variance << ", std dev: " << stats.stddev << std::endl;
#endif

  return stats;
}

void ScaleAccumRender::render(const gfx::DeviceContext& device_context,
                              QueryFramebuffer& framebuffer,
                              const uint32_t width,
                              const uint32_t height,
                              const Texture2dArray* comp_texture_array) {
  auto gpu_id = device_context.getGpuId();
  auto& gpu_data = getGpuData(gpu_id);

  auto fbo = framebuffer.getFramebuffer();
  CHECK(fbo != nullptr);

  auto gl_context = OpenGLContext::getGLFromDevice(device_context);

  Texture2d* extent_texture = nullptr;

  // the 2nd pass of the accumulation, when using 1 gpu, does not
  // do anything with the ids, or in other words GL_COLOR_ATTACHMENT1 of
  // the fbo, so disable it.

  // TODO(croot): re-activate GL_COLOR_ATTACHMENT1/2 after we're all done?
  // TODO(croot): improve this API:
  // 1) the enable/disableAttachment functions should maybe return true/false
  //    if the attachment was changed? But how would we deal with the multiple
  //    attachment methods?
  // 2) add a separate activate method just for drawing and only temporarily
  //    enables/disables the attachments provided?
  // 3) improve the activateEnabledAttachmentsForDrawing method name?
  fbo->getAttachmentManager().disableAttachment(Framebuffer::Attachment::kColor1);
  fbo->getAttachmentManager().disableAttachment(Framebuffer::Attachment::kColor2);
  fbo->getAttachmentManager().disableAttachment(Framebuffer::Attachment::kColor3);
  fbo->activateEnabledAttachmentsForDrawing();

  if (accumulator_type_ == AccumulatorType::kDensity &&
      (do_find_min_density_ || do_find_max_density_ || do_find_std_dev_)) {
    // there should only be 1 accumulation texture when the accumulation
    // type is DENSITY

    // Get the extents from the texture pools. This involves building a shader
    // and running a full-screen pass.
    RenderAccumStats accum_stats;
    extent_texture = gpu_data.getAccumTxPool().acquireExtentsTexture();
    CHECK(extent_texture);
    if (comp_texture_array) {  // compositor texture array
      CHECK_GE(comp_texture_array->getDepth(), 1u) << "GpuId: " << gpu_id;
      accum_stats =
          runExtentsPass(device_context,
                         gpu_data.getRootPerGpuData().getAccumExtentsMaterials(),
                         extent_texture,
                         nullptr,
                         comp_texture_array,
                         do_find_std_dev_,
                         width,
                         height);
    } else {
      CHECK_EQ(gpu_data.accumulator_texture_array.size(), 1u) << "GpuId: " << gpu_id;
      accum_stats =
          runExtentsPass(device_context,
                         gpu_data.getRootPerGpuData().getAccumExtentsMaterials(),
                         extent_texture,
                         gpu_data.accumulator_texture_array[0],
                         nullptr,
                         do_find_std_dev_,
                         width,
                         height);
    }
    accum_stats_ = std::make_unique<RenderAccumStats>(std::move(accum_stats));
  }

  // make sure the command buffer is flushed to ensure all previous commands are
  // buffered first

  gl_context->flush();

  ScopeGuard const release_texture = [&] {
    if (extent_texture) {
      gpu_data.getAccumTxPool().releaseExtentsTexture(extent_texture);
    }
  };

  ScopeGuard reset_pipeline = [&] { gl_context->unbindPipeline(); };

  gfx::Material* accum_material_ptr = nullptr;
  if (comp_texture_array) {
    accum_material_ptr = gpu_data.accum_2nd_pass_material_array.get();
  } else {
    accum_material_ptr = gpu_data.accum_2nd_pass_material_single.get();
  }

  if (comp_texture_array) {
    accum_material_ptr->setImageLoadStoreAttribute("inTxArrayPixelCounter",
                                                   *comp_texture_array);
  } else {
    accum_material_ptr->setImageLoadStoreAttribute("inTxPixelCounter",
                                                   gpu_data.accumulator_texture_array);
  }

  if (do_find_min_density_ || do_find_max_density_ || do_find_std_dev_) {
    CHECK(extent_texture);
    accum_material_ptr->setSamplerAttribute("densityExtents", *extent_texture);
  }

  bool use_domain, use_range;
  switch (accumulator_type_) {
    case AccumulatorType::kMin:
    case AccumulatorType::kMax:
    case AccumulatorType::kBlend:
      use_domain = false;
      use_range = false;
      break;
    case AccumulatorType::kDensity:
    case AccumulatorType::kPct:
      use_domain = true;
      use_range = true;
      break;
    default:
      THROW_RUNTIME_EX("Accumulator type " + to_string(accumulator_type_) +
                       " is currently unsupported for rendering");
  }

  parent_scale_.bindUniforms(*accum_material_ptr,
                             "_ACCUMULATION",  // TODO(croot): expose as a
                                               // global
                             use_domain,
                             use_range,
                             false,
                             nullptr);

  accum_material_ptr->setUniformAttribute<uint32_t>("minDensity", min_density_);
  accum_material_ptr->setUniformAttribute<uint32_t>("maxDensity", max_density_);
  accum_material_ptr->setUniformAttribute<float>("minStdDev",
                                                 static_cast<float>(num_min_std_dev_));
  accum_material_ptr->setUniformAttribute<float>("maxStdDev",
                                                 static_cast<float>(num_max_std_dev_));

  parent_scale_.bindAccumulatorColors(*accum_material_ptr, "inColors");

  if (comp_texture_array) {
    gl_context->bindPipeline(*gpu_data.pipelines[kAccum][kArray]);
  } else {
    gl_context->bindPipeline(*gpu_data.pipelines[kAccum][kSingle]);
  }

  gl_context->drawFullscreenQuad();
}

const std::vector<Texture2d*>& ScaleAccumRender::getTextureArrayRef(const GpuId& gpu_id) {
  return getGpuData(gpu_id).accumulator_texture_array;
}

void ScaleAccumRender::buildSubroutineBindings(ShaderManager::Builder& builder) {
  builder.addSubroutineBinding("getAccumulatedColor", "", true);

  builder.addSubroutineBinding("getMinDensity", "getUniformMinDensity", true);
  builder.addSubroutineBinding("getMaxDensity", "getUniformMaxDensity", true);
  builder.addSubroutineBinding("calcMeanStdDev", "getEmptyMeanStdDev", true);

  if (do_find_min_density_ || do_find_max_density_ || do_find_std_dev_) {
    if (do_find_min_density_) {
      if (num_min_std_dev_ > 0) {
        builder.addSubroutineBinding("getMinDensity", "getStdDevMinDensity", true);
      } else {
        builder.addSubroutineBinding("getMinDensity", "getTextureMinDensity", true);
      }
    }

    if (do_find_max_density_) {
      if (num_max_std_dev_ > 0) {
        builder.addSubroutineBinding("getMaxDensity", "getStdDevMaxDensity", true);
      } else {
        builder.addSubroutineBinding("getMaxDensity", "getTextureMaxDensity", true);
      }
    }

    if (do_find_std_dev_) {
      builder.addSubroutineBinding("calcMeanStdDev", "getTextureMeanStdDev", true);
    }
  }

  std::string accum_function_name;
  switch (accumulator_type_) {
    case AccumulatorType::kMin:
      accum_function_name = "getMinAccumulatedColor";
      break;
    case AccumulatorType::kMax:
      accum_function_name = "getMaxAccumulatedColor";
      break;
    case AccumulatorType::kBlend:
      accum_function_name = "getBlendAccumulatedColor";
      break;
    case AccumulatorType::kDensity:
      accum_function_name = "getDensityAccumulatedColor";
      break;
    case AccumulatorType::kPct:
      accum_function_name = "getPctAccumulatedColor";
      break;
    default:
      THROW_RUNTIME_EX("Accumulator type " + to_string(accumulator_type_) +
                       " is currently unsupported for rendering");
  }
  builder.addSubroutineBinding("getAccumulatedColor", accum_function_name, true);

  parent_scale_.buildSubroutineBindings(
      builder,
      "_ACCUMULATION",  // TODO(croot): expose as a global
      true);
}

ScaleAccumRender::ShaderBuilderPair ScaleAccumRender::get2ndPassShaderBuilders(
    uint32_t num_textures) {
  auto& shader_mgr = render_context_.getShaderManager();
  auto builders = shader_mgr.createBuilderVector(
      {{"Rendering/fullScreenTriangle.vert"}, {"Scales/accumulatorScale_2ndPass.frag"}});

  builders[1]->replaceAllTags("name", parent_scale_.getName());
  // TODO(scb): resource bindings can be more dynamic (uniforms etc)
  builders[1]->replaceAllTags("numAccumColors", std::to_string(num_values_));
  builders[1]->replaceAllTags("numAccumTextures", std::to_string(num_textures));

  std::string suffix = "_ACCUMULATION";
  std::string scale_code = parent_scale_.getGLSLCode(nullptr, suffix, false);
  builders[1]->replaceFunctionDefinition("getDensityColor", scale_code, true);

  const auto func_signature = parent_scale_.getScaleGLSLFuncName(suffix, false) + "(pct)";
  builders[1]->replaceAll("getDensityColor(pct)", func_signature);
  builders[1]->replaceAll("getPctColor(pct)", func_signature);

  // handle common subroutines
  buildSubroutineBindings(*builders[1]);

  // create a multi-gpu builder
  auto builders_multi = shader_mgr.cloneBuilderVector(builders);

  // set single vs multi gpu specific subroutines
  builders[1]->addSubroutineBinding("getAccumulatedCnt", "getTxAccumulatedCnt", true);
  builders_multi[1]->addSubroutineBinding(
      "getAccumulatedCnt", "getTxArrayAccumulatedCnt", true);

  return std::make_pair(std::move(builders), std::move(builders_multi));
}

void ScaleAccumRender::bindScaleSubroutines(ShaderManager::Builder& builder) {
  if (builder.getShaderStage() == ShaderStage::kFragment) {
    builder.addSubroutineBinding("accumulate", getSubroutineName(), true);
  }
}

void ScaleAccumRender::initGpuResources(QueryRendererContext& render_context,
                                        bool initializing) {
  // Get the number of texture to use per-gpu
  uint32_t texture_array_size = getNumTextures();

  if (!per_gpu_data_map_.size()) {
    if (!initializing) {
      // doing a lazy init, so only initialize when properly instructed to do so
      return;
    }

    // There's currently no clear way to determine if a query is going to result in
    // single or multi-gpu results from here, so we build two versions of the shaders
    // in advance, and select the correct one during the render call.
    // If we switch to always using texture arrays, or we are able to cleanly determine
    // single vs multi-gpu earlier in the setup process we can change this, but this is
    // low overhead enough to not stress about it.
    auto [builders_single, builders_multi] = get2ndPassShaderBuilders(texture_array_size);
    auto caches_single =
        render_context_.getShaderManager().createCacheVector(builders_single);
    auto caches_multi =
        render_context_.getShaderManager().createCacheVector(builders_multi);
    for (auto& root_gpu_data : render_context_.getGlobalContext().getRootPerGpuData()) {
      auto rtn = per_gpu_data_map_.try_emplace(root_gpu_data->getGpuId(), *root_gpu_data);
      auto& gpu_data = rtn.first->second;
      DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), true);
      gpu_data.accum_2nd_pass_material_single =
          gpu_data.getResourceManager().createMaterial("Accum 2nd Pass Single",
                                                       caches_single);
      gpu_data.accum_2nd_pass_material_array =
          gpu_data.getResourceManager().createMaterial("Accum 2nd Pass Multi",
                                                       caches_multi);
    }

    render_context.addAccumulatorScale(parent_scale_.getName());
    just_built_ = true;
    is_shader_dirty_ = false;
  } else if (!just_built_ && is_shader_dirty_) {
    auto [builders_single, builders_multi] = get2ndPassShaderBuilders(texture_array_size);
    auto caches_single =
        render_context_.getShaderManager().createCacheVector(builders_single);
    auto caches_multi =
        render_context_.getShaderManager().createCacheVector(builders_multi);
    for (auto& gpu_data_itr : per_gpu_data_map_) {
      auto& gpu_data = gpu_data_itr.second;
      DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), true);
      gpu_data.accum_2nd_pass_material_single =
          gpu_data.getResourceManager().createMaterial("Accum 2nd Pass Single",
                                                       caches_single);
      gpu_data.accum_2nd_pass_material_array =
          gpu_data.getResourceManager().createMaterial("Accum 2nd Pass Multi",
                                                       caches_multi);
    }
    is_shader_dirty_ = false;
  } else {
    just_built_ = false;
  }

  destroyPipelines();

  //
  // populate pipeline descriptors
  //

  // all PDs default
  pipeline_descriptors_[kExtents] = std::make_unique<gfx::PipelineDescriptor>();
  pipeline_descriptors_[kStdDev] = std::make_unique<gfx::PipelineDescriptor>();
  pipeline_descriptors_[kAccum] = std::make_unique<gfx::PipelineDescriptor>();

  //
  // create pipelines
  //

  for (auto& gpu_data_itr : per_gpu_data_map_) {
    auto& gpu_data = gpu_data_itr.second;
    DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), true);

    // extents (single)
    gpu_data.pipelines[kExtents][kSingle] = gpu_data.getResourceManager().createPipeline(
        "ScaleAccum Extents Single",
        pipeline_descriptors_[kExtents].get(),
        gpu_data.getRootPerGpuData().getAccumExtentsMaterials().textureExtents.get());

    // extents (array)
    gpu_data.pipelines[kExtents][kArray] = gpu_data.getResourceManager().createPipeline(
        "ScaleAccum Extents Array",
        pipeline_descriptors_[kExtents].get(),
        gpu_data.getRootPerGpuData()
            .getAccumExtentsMaterials()
            .textureArrayExtents.get());

    // stddev (single)
    gpu_data.pipelines[kStdDev][kSingle] = gpu_data.getResourceManager().createPipeline(
        "ScaleAccum StdDev Single",
        pipeline_descriptors_[kStdDev].get(),
        gpu_data.getRootPerGpuData().getAccumExtentsMaterials().textureStdDev.get());

    // stddev (array)
    gpu_data.pipelines[kStdDev][kArray] = gpu_data.getResourceManager().createPipeline(
        "ScaleAccum StdDev Array",
        pipeline_descriptors_[kStdDev].get(),
        gpu_data.getRootPerGpuData().getAccumExtentsMaterials().textureArrayStdDev.get());

    // accum (single)
    gpu_data.pipelines[kAccum][kSingle] = gpu_data.getResourceManager().createPipeline(
        "ScaleAccum Accum Single",
        pipeline_descriptors_[kAccum].get(),
        gpu_data.accum_2nd_pass_material_single.get());

    // accum (array)
    gpu_data.pipelines[kAccum][kArray] = gpu_data.getResourceManager().createPipeline(
        "ScaleAccum Accum Array",
        pipeline_descriptors_[kAccum].get(),
        gpu_data.accum_2nd_pass_material_array.get());
  }
}

void ScaleAccumRender::clearResources() {
  DeviceContext::ContextGuard ctx_guard(nullptr, true);
  for (auto& gpu_data_itr : per_gpu_data_map_) {
    auto& gpu_data = gpu_data_itr.second;

    // release any accum textures still checked out
    if (gpu_data.accumulator_texture_array.size() && gpu_data.hasAccumTxPool()) {
      ctx_guard.activate(&gpu_data.getDeviceContext());
      gpu_data.getAccumTxPool().releaseAccumTextures(gpu_data.accumulator_texture_array);
    }
    gpu_data.accum_2nd_pass_material_single = nullptr;
    gpu_data.accum_2nd_pass_material_array = nullptr;
  }
}

void ScaleAccumRender::destroyPipelines() {
  for (auto& gpu_data_itr : per_gpu_data_map_) {
    auto& gpu_data = gpu_data_itr.second;
    DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), true);
    if (gpu_data.pipelines[kExtents][kSingle]) {
      gpu_data.getResourceManager().destroyPipeline(
          std::move(gpu_data.pipelines[kExtents][kSingle]));
    }
    if (gpu_data.pipelines[kExtents][kArray]) {
      gpu_data.getResourceManager().destroyPipeline(
          std::move(gpu_data.pipelines[kExtents][kArray]));
    }
    if (gpu_data.pipelines[kStdDev][kSingle]) {
      gpu_data.getResourceManager().destroyPipeline(
          std::move(gpu_data.pipelines[kStdDev][kSingle]));
    }
    if (gpu_data.pipelines[kStdDev][kArray]) {
      gpu_data.getResourceManager().destroyPipeline(
          std::move(gpu_data.pipelines[kStdDev][kArray]));
    }
    if (gpu_data.pipelines[kAccum][kSingle]) {
      gpu_data.getResourceManager().destroyPipeline(
          std::move(gpu_data.pipelines[kAccum][kSingle]));
    }
    if (gpu_data.pipelines[kAccum][kArray]) {
      gpu_data.getResourceManager().destroyPipeline(
          std::move(gpu_data.pipelines[kAccum][kArray]));
    }
  }
  pipeline_descriptors_[kExtents] = nullptr;
  pipeline_descriptors_[kStdDev] = nullptr;
  pipeline_descriptors_[kAccum] = nullptr;
}

std::string ScaleAccumRender::toString() const {
  return parent_scale_.getName();
}

}  // namespace QueryRenderer
