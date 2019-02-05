#ifndef QUERYRENDERER_QUERYIDMAPPBOPOOL_H_
#define QUERYRENDERER_QUERYIDMAPPBOPOOL_H_

#include "BaseQueryRsrcPool.h"
#include "QueryIdMapPixelBuffer.h"
#include "Types.h"

namespace QueryRenderer {

template <typename T = unsigned int>
class QueryIdMapPboPool
    : public BaseQueryRsrcPool<QueryIdMapPixelBuffer<T>, 300000, size_t, size_t> {
 public:
  QueryIdMapPboPool(::GfxDriver::GL::GLResourceManager& rsrcMgr)
      : BaseQueryRsrcPool<QueryIdMapPixelBuffer<T>, 300000, size_t, size_t>(rsrcMgr) {}
  ~QueryIdMapPboPool() override {}

 private:
  std::shared_ptr<QueryIdMapPixelBuffer<T>> _initializeRsrc(size_t width,
                                                            size_t height) final {
    return std::make_shared<QueryIdMapPixelBuffer<T>>(this->_rsrcMgr, width, height);
  }

  void _updateRsrc(std::shared_ptr<QueryIdMapPixelBuffer<T>>& rsrcPtr,
                   size_t width,
                   size_t height) final {
    rsrcPtr->resize(width, height);
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYIDMAPPBOPOOL_H_
