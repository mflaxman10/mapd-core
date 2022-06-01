#pragma once

#include <cstdint>
#include <memory>
#include <variant>
#include <vector>

#include "GfxDriver/Colors/ColorUnion.h"
#include "QueryRenderer/Marks/RenderProperty.h"
#include "Shared/EnumBitmaskOps.h"

namespace QueryRenderer {

class QueryRendererContext;
class BaseQueryDataTableShPtr;

// TODO(scb): Consider moving this to BaseRenderProperty to enable
// get/set of values via base class API
using RenderPropertyValue = std::variant<float, gfx::ColorUnion, int>;

struct RenderPropertyCreateInfo {
  enum class Type {
    kNone = 0,
    kExtendedCoords = 1 << 0,
    kFillColor = 1 << 1,
    kFillOpacity = 1 << 2,
    kStrokeColor = 1 << 3,
    kStrokeOpacity = 1 << 4,
    kStrokeWidth = 1 << 5,
    kLineJoinType = 1 << 6,
    kMiterLimit = 1 << 7
  };

  Type type = Type::kNone;
  RenderPropertyFlagBits flag_bits = RenderPropertyFlagBits::kUnspecified;
  bool is_required = true;
  RenderPropertyValue default_value = {};
  QueryDataType data_type;
  std::function<int(const std::string&)> string_convert_func = nullptr;
};

class RenderPropertyContainer {
 public:
  explicit RenderPropertyContainer(QueryRendererContext& ctx,
                                   BaseRenderProperty::BaseMarkFacade& mark_facade,
                                   std::vector<RenderPropertyCreateInfo>&& create_infos);

  void initFromJSONObj(const JSONLocation& obj_loc, bool data_changed);

  // returns ids.size changed, id values changed
  std::pair<bool, bool> initIds(const bool data_changed, QueryDataTableShPtr data);

  bool isFillActive() const;
  bool isStrokeActive() const;

  // all query-based shaders should have a "key"
  KeyRenderProperty key;
  std::vector<RenderProperty<uint64_t>> ids;

  // Base properties (all Marks support)
  RenderProperty<float> x;
  RenderProperty<float> y;
  RenderProperty<float> opacity;

  // Fill properties
  std::unique_ptr<BaseRenderProperty> fill_color;
  std::unique_ptr<BaseRenderProperty> fill_opacity;

  // Stroke properties
  std::unique_ptr<BaseRenderProperty> stroke_color;
  std::unique_ptr<BaseRenderProperty> stroke_opacity;
  std::unique_ptr<BaseRenderProperty> stroke_width;
  std::unique_ptr<BaseRenderProperty> line_join_type;
  std::unique_ptr<BaseRenderProperty> miter_limit;

  using ValidateFunc = std::function<void(const std::string&, const JSONLocation&)>;
  using JSONParseCBFunc = std::function<void(BaseRenderProperty*, const JSONLocation&)>;
  using JSONParseEmptyCBFunc =
      std::function<void(BaseRenderProperty*,
                         const JSONLocation&,
                         const RenderPropertyValue& default_value)>;

 private:
  rapidjson::Pointer properties_json_path_;
  QueryRendererContext& ctx_;
  BaseRenderProperty::BaseMarkFacade& mark_facade_;
  const std::vector<RenderPropertyCreateInfo> create_infos_;
  RenderPropertyCreateInfo::Type prop_types_;

  // Visibility flags (checks if feature may not be fully transparent)
  bool is_fill_active_;
  bool is_stroke_active_;

  enum class CreateType { kFloat, kColor, kEnum, kCOUNT };
  std::unique_ptr<BaseRenderProperty> createProperty(const CreateType type,
                                                     const std::string& name,
                                                     const RenderPropertyCreateInfo& ci);

  JSONLocation initPropFromJSONObj(const bool data_changed,
                                   const JSONLocation& prop_loc,
                                   BaseRenderProperty* prop,
                                   const RenderPropertyValue& default_value,
                                   ValidateFunc validate_type_func,
                                   JSONParseEmptyCBFunc post_empty_func,
                                   JSONParseCBFunc post_update_func = nullptr,
                                   JSONParseCBFunc post_data_update_func = nullptr,
                                   JSONParseCBFunc post_up_to_date_func = nullptr);
};

std::ostream& operator<<(std::ostream& os, RenderPropertyCreateInfo::Type type);

}  // namespace QueryRenderer

ENABLE_BITMASK_OPS(::QueryRenderer::RenderPropertyCreateInfo::Type);
