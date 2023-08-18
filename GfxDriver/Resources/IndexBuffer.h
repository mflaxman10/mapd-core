#pragma once

#include "GfxDriver/Resources/BufferWrapper.h"

#include <memory>

#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"
#include "GfxDriver/TypeGLSL.h"

namespace gfx {

class IndexBuffer : public BufferWrapper {
 public:
  explicit IndexBuffer(std::string_view resource_tracking_string,
                       BufferAllocatorShPtr buffer_allocator,
                       const BufferCreateInfo& create_info,
                       IndexBufferDataType data_type,
                       std::optional<LoggingCallback> oom_logging_cb);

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
    if constexpr (std::is_same_v<T, uint16_t>) {
      CHECK_EQ(data_type_, IndexBufferDataType::kUnsigned16);
    } else if constexpr (std::is_same_v<T, uint32_t>) {
      CHECK_EQ(data_type_, IndexBufferDataType::kUnsigned32);
    } else {
      CHECK(false) << "Invalid data type for index buffer, must be uint16_t or uint32_t";
    }
    primitive_assembly_dependency_->markPrimitiveAssembliesDirty();
    BufferWrapper::create(&indices[0], indices.size() * sizeof(T));
    num_items_ = indices.size();
  }

 private:
  IndexBufferDataType data_type_;
  uint32_t num_items_;
  std::unique_ptr<PrimitiveAssemblyDependency> primitive_assembly_dependency_;
};

inline IndexBuffer* index_buffer_cast(const BufferWrapperUqPtr& ptr) {
  CHECK_EQ(ptr->getType(), BufferType::kIndexBuffer);
  return static_cast<IndexBuffer*>(ptr.get());
}

}  // namespace gfx
