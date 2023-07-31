#pragma once

#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/BufferWrapper.h"
#include "GfxDriver/TypeGLSL.h"
#include "GfxDriver/Types.h"
#include "Shared/ShapeDrawData.h"

namespace gfx {

class BaseIndirectDrawBuffer : public BufferWrapper {
 public:
  explicit BaseIndirectDrawBuffer(resource_ptr<Buffer> buffer)
      : BufferWrapper(std::move(buffer)) {}

  ~BaseIndirectDrawBuffer() override {}

  uint32_t numItems() const { return getNumBytes() / getStructByteSize(); }
  virtual uint32_t getStructByteSize() const = 0;
};

template <typename T>
class BaseIndirectDrawTemplateBuffer : public BaseIndirectDrawBuffer {
 public:
  explicit BaseIndirectDrawTemplateBuffer(resource_ptr<Buffer> buffer)
      : BaseIndirectDrawBuffer(std::move(buffer)) {}

  explicit BaseIndirectDrawTemplateBuffer(resource_ptr<Buffer> buffer,
                                          const std::vector<T>& items)
      : BaseIndirectDrawTemplateBuffer(std::move(buffer)) {
    create(items);
  }

  ~BaseIndirectDrawTemplateBuffer() override {}

  uint32_t getStructByteSize() const override { return static_cast<uint32_t>(sizeof(T)); }

  void create(const std::vector<T>& indirectDrawData,
              std::optional<LoggingCallback> oom_logging_cb = std::nullopt) {
    BufferWrapper::create(&indirectDrawData[0],
                          static_cast<uint64_t>(indirectDrawData.size() * sizeof(T)),
                          oom_logging_cb);
  }

  void create(const void* data,
              uint64_t numBytes,
              std::optional<LoggingCallback> oom_logging_cb = std::nullopt) override {
    RUNTIME_EX_ASSERT(numBytes % sizeof(T) == 0,
                      "Cannot allocate an indirect draw buffer of type " +
                          to_string(getResourceType()) + " with " +
                          std::to_string(numBytes) +
                          " bytes. The size of the buffer must be a multiple of " +
                          std::to_string(sizeof(T)));

    BufferWrapper::create(data, numBytes, oom_logging_cb);
  }
};

struct IndirectDrawVertexBufferCreateInfo : public BufferCreateInfo {
  IndirectDrawVertexBufferCreateInfo(
      const std::vector<IndirectDrawVertexData>& items,
      const BufferAccessType access_type = BufferAccessType::kDeviceLocal)
      : BufferCreateInfo{BufferType::kIndirectDrawVertexBuffer,
                         // setting size to 0 because the size is implied by
                         // 'items' and the buffer size won't be set until after the
                         // transfer is complete
                         0,
                         // setting transfer dest bit because 'items' will be transferred
                         BufferUsageBits::kTransferDestBit,
                         access_type}
      , items{items} {}

  const std::vector<IndirectDrawVertexData>& items;
};

class IndirectDrawVertexBuffer
    : public BaseIndirectDrawTemplateBuffer<IndirectDrawVertexData> {
 public:
  explicit IndirectDrawVertexBuffer(resource_ptr<Buffer> buffer);

  explicit IndirectDrawVertexBuffer(resource_ptr<Buffer> buffer,
                                    const std::vector<IndirectDrawVertexData>& items);

  ~IndirectDrawVertexBuffer() override {}
};

struct IndirectDrawIndexBufferCreateInfo : public BufferCreateInfo {
  IndirectDrawIndexBufferCreateInfo(
      const std::vector<IndirectDrawIndexData>& items,
      const BufferAccessType access_type = BufferAccessType::kDeviceLocal)
      : BufferCreateInfo{BufferType::kIndirectDrawIndexBuffer,
                         // setting size to 0 because the size is implied by
                         // 'items' and the buffer size won't be set until after the
                         // transfer is complete
                         0,
                         // setting transfer dest bit because 'items' will be transferred
                         BufferUsageBits::kTransferDestBit,
                         access_type}
      , items{items} {}

  const std::vector<IndirectDrawIndexData>& items;
};

class IndirectDrawIndexBuffer
    : public BaseIndirectDrawTemplateBuffer<IndirectDrawIndexData> {
 public:
  explicit IndirectDrawIndexBuffer(resource_ptr<Buffer> buffer);

  explicit IndirectDrawIndexBuffer(resource_ptr<Buffer> buffer,
                                   const std::vector<IndirectDrawIndexData>& items);

  ~IndirectDrawIndexBuffer() override {}
};

}  // namespace gfx
