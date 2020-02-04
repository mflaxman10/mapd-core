#pragma once

#include <cstdint>
#include <memory>

#include <boost/noncopyable.hpp>

namespace GfxDriver {

class DeviceMemoryMgr : boost::noncopyable {
 public:
  struct Allocation : boost::noncopyable {
    virtual ~Allocation() = default;
    virtual uint64_t size() = 0;
    virtual int exportHandle() = 0;
  };

  virtual ~DeviceMemoryMgr() = default;
  virtual std::shared_ptr<Allocation> allocExportable(uint64_t size) = 0;
  virtual void freeAllocation(std::shared_ptr<Allocation> alloc) = 0;
};

}  // namespace GfxDriver
