#pragma once

#include "GfxDriver/Resources/BufferWrapper.h"

#include <memory>

#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"
#include "GfxDriver/TypeGLSL.h"

namespace gfx {

namespace type_traits {

template <typename T>
struct get_associated_index_type {
  static constexpr IndexBufferDataType value() {
    static_assert(std::is_same_v<T, uint16_t> || std::is_same_v<T, uint32_t>);
    if constexpr (std::is_same_v<T, uint16_t>) {  // NOLINT
      return IndexBufferDataType::kUnsigned16;
    }
    return IndexBufferDataType::kUnsigned32;
  }
};

}  // namespace type_traits

struct IndexBufferCreateInfo : public BufferCreateInfo {
  IndexBufferCreateInfo(
      const IndexBufferDataType index_type = IndexBufferDataType::kUnsigned32,
      const uint64_t size = 0,
      const BufferUsageBits usage = BufferUsageBits::kNone,
      const BufferAccessType access_type = BufferAccessType::kDeviceLocal)
      : BufferCreateInfo{BufferType::kIndexBuffer, size, usage, access_type}
      , index_type{index_type} {
    CHECK_EQ(size % static_cast<size_t>(index_type), 0ul)
        << size << " " << static_cast<int>(index_type);
  }

  IndexBufferDataType index_type;
};

template <typename T>
struct IndexBufferDataCreateInfo : public IndexBufferCreateInfo {
  IndexBufferDataCreateInfo(
      const std::vector<T>& items,
      // setting transfer dest because 'items' will be transferred
      const BufferUsageBits usage = BufferUsageBits::kTransferDestBit,
      const BufferAccessType access_type = BufferAccessType::kDeviceLocal)
      : IndexBufferCreateInfo{type_traits::get_associated_index_type<T>::value(),
                              // setting size to 0 because the size is implied by
                              // 'items' and the buffer size won't be set until after the
                              // transfer is complete
                              0,
                              usage,
                              access_type}
      , items{items} {}

  const std::vector<T>& items;
};

class IndexBuffer : public BufferWrapper {
 public:
  explicit IndexBuffer(resource_ptr<Buffer> buffer,
                       IndexBufferDataType data_type = IndexBufferDataType::kUnsigned32);

  template <typename T>
  explicit IndexBuffer(resource_ptr<Buffer> buffer, const std::vector<T>& items)
      : IndexBuffer(std::move(buffer),
                    type_traits::get_associated_index_type<T>::value()) {
    create(items);
  }

  ~IndexBuffer() override = default;

  uint32_t numItems() const { return num_items_; }

  IndexBufferDataType getIndexDataType() const { return data_type_; }
  uint32_t getIndexDataTypeByteSize() const { return static_cast<uint32_t>(data_type_); }

  void create(const void* data,
              uint64_t num_bytes,
              std::optional<LoggingCallback> oom_logging_cb = std::nullopt) override;
  void rebuild(const void* data,
               uint64_t num_bytes,
               std::optional<LoggingCallback> oom_logging_cb = std::nullopt) override;

  PrimitiveAssemblyDependency* getPrimitiveAssemblyDependency() const {
    return primitive_assembly_dependency_.get();
  }

  template <typename T>
  void create(const std::vector<T>& indices) {
    CHECK_EQ(data_type_, type_traits::get_associated_index_type<T>::value());
    primitive_assembly_dependency_->markPrimitiveAssembliesDirty();
    BufferWrapper::create(&indices[0], indices.size() * sizeof(T));
    num_items_ = indices.size();
  }

 private:
  IndexBufferDataType data_type_;
  uint32_t num_items_;
  std::unique_ptr<PrimitiveAssemblyDependency> primitive_assembly_dependency_;
};

}  // namespace gfx
