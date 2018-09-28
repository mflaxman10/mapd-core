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
  QueryIdMapPboPool(const ::GfxDriver::GL::GLResourceManagerShPtr& rsrcMgr)
      : BaseQueryRsrcPool<QueryIdMapPixelBuffer<T>, 300000, size_t, size_t>(rsrcMgr) {}
  ~QueryIdMapPboPool() {}

 private:
  std::shared_ptr<QueryIdMapPixelBuffer<T>> _initializeRsrc(size_t width,
                                                            size_t height) final {
    auto rsrcMgr = this->_rsrcMgrPtr.lock();
    CHECK(rsrcMgr);
    return std::make_shared<QueryIdMapPixelBuffer<T>>(rsrcMgr.get(), width, height);
  }

  void _updateRsrc(std::shared_ptr<QueryIdMapPixelBuffer<T>>& rsrcPtr,
                   size_t width,
                   size_t height) final {
    rsrcPtr->resize(width, height);
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYIDMAPPBOPOOL_H_
