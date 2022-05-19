#pragma once

#include <cstdint>

#include "QueryRenderer/Marks/RenderProperty.h"

namespace QueryRenderer {

class QueryRendererContext;
class BaseQueryDataTableShPtr;

class RenderPropertyContainer {
 public:
  explicit RenderPropertyContainer(QueryRendererContext& ctx,
                                   BaseRenderProperty::BaseMarkFacade& mark_facade);

  void initFromJSONObj(const JSONLocation& obj_loc, bool data_changed);

  // returns ids.size changed, id values changed
  std::pair<bool, bool> initIds(const bool data_changed, QueryDataTableShPtr data);

  // all query-based shaders should have a "key"
  KeyRenderProperty key;
  std::vector<RenderProperty<uint64_t>> ids;

  // Base properties (all Marks support)
  RenderProperty<float> x;
  RenderProperty<float> y;
  RenderProperty<float> opacity;

 private:
  rapidjson::Pointer properties_json_path_;
  QueryRendererContext& ctx_;
  BaseRenderProperty::BaseMarkFacade& mark_facade_;
};

}  // namespace QueryRenderer
