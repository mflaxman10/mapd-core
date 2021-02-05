#pragma once

#include "QueryRenderer/Rendering/BaseQueryRsrcPool.h"
#include "QueryRenderer/Rendering/QueryIdMapPixelBuffer.h"
#include "QueryRenderer/Rendering/Types.h"

namespace QueryRenderer {

template <typename T = unsigned int>
class QueryIdMapPboPool
    : public BaseQueryRsrcPool<QueryIdMapPixelBuffer<T>, 300000, size_t, size_t> {
 public:
  QueryIdMapPboPool(GfxDriver::ResourceManager& resource_mgr)
      : resource_mgr_(resource_mgr) {}
  ~QueryIdMapPboPool() override {}

 private:
  std::shared_ptr<QueryIdMapPixelBuffer<T>> initializeRsrc(size_t width,
                                                           size_t height) final {
    return std::make_shared<QueryIdMapPixelBuffer<T>>(this->resource_mgr_, width, height);
  }

  void updateRsrc(std::shared_ptr<QueryIdMapPixelBuffer<T>>& rsrc_ptr,
                  size_t width,
                  size_t height) final {
    rsrc_ptr->resize(width, height);
  }

  gfx::ResourceManager& resource_mgr_;
};

}  // namespace QueryRenderer
