#pragma once

#include "BaseQueryRsrcPool.h"

namespace QueryRenderer {

template <typename T>
class QueryBufferPool : public BaseQueryRsrcPool<T, 300000, size_t> {
 public:
  QueryBufferPool(gfx::InteropBufferManager& interop_buffer_mgr)
      : BaseQueryRsrcPool<T, 300000, size_t>(interop_buffer_mgr), _totalUsedBytes(0) {}
  ~QueryBufferPool() override {}

  size_t getTotalUsedBytes() const { return _totalUsedBytes; }

 private:
  std::shared_ptr<T> _initializeRsrc(size_t numBytes) final {
    _totalUsedBytes += numBytes;
    return std::make_shared<T>(this->interop_buffer_mgr_, numBytes);
  }

  void _updateRsrc(std::shared_ptr<T>& rsrcPtr, size_t numBytes) final {
    auto currBytes = rsrcPtr->getNumBytes();
    rsrcPtr->rebuild(numBytes);
    if (currBytes > numBytes) {
      _totalUsedBytes -= (currBytes - numBytes);
    } else {
      _totalUsedBytes += (numBytes - currBytes);
    }
  }

  void _inactivateRsrc(T* inactivatedRsrc) noexcept final { inactivatedRsrc->reset(); }

  void _deleteRsrc(const T* deletedRsrcPtr) final {
    _totalUsedBytes -= deletedRsrcPtr->getNumBytes();
  }

  size_t _totalUsedBytes;
};

}  // namespace QueryRenderer
