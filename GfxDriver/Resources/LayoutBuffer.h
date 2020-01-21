#pragma once

#include "GfxDriver/Pipeline/LayoutManager.h"
#include "GfxDriver/Resources/BufferLayout.h"
#include "GfxDriver/Resources/BufferWrapper.h"
#include "GfxDriver/Types.h"

namespace GfxDriver {

class LayoutBuffer : public BufferWrapper {
 public:
  explicit LayoutBuffer(resource_ptr<Buffer> buffer);

  virtual ~LayoutBuffer() override = default;

  LayoutManager& getLayoutManager();
  const LayoutManager& getLayoutManager() const;

  void makeEmpty() override;

  virtual void createWithLayout(const void* data,
                                const uint64_t num_bytes,
                                const BufferLayoutShPtr& layout);

  virtual void updateSubDataWithLayout(const void* data,
                                       const uint64_t num_bytes,
                                       const uint64_t offset_bytes,
                                       const BufferLayoutShPtr& layout);

 private:
  std::unique_ptr<LayoutManager> layout_mgr_;
};

}  // namespace GfxDriver
