#include "GfxDriver/Resources/IndexBuffer.h"

namespace gfx {

IndexBuffer::IndexBuffer(std::string_view resource_tracking_string,
                         BufferAllocatorShPtr buffer_allocator,
                         const BufferCreateInfo& create_info,
                         IndexBufferDataType data_type,
                         std::optional<LoggingCallback> oom_logging_cb)
    : BufferWrapper(resource_tracking_string,
                    std::move(buffer_allocator),
                    create_info,
                    oom_logging_cb)
    , data_type_{data_type}
    , num_items_{0}
    , primitive_assembly_dependency_{std::make_unique<PrimitiveAssemblyDependency>()} {}

void IndexBuffer::create(const void* data,
                         uint64_t num_bytes,
                         std::optional<LoggingCallback> oom_logging_cb) {
  auto typesz = getIndexDataTypeByteSize();
  RUNTIME_EX_ASSERT(num_bytes % typesz == 0,
                    "Cannot allocate an index buffer of type " + to_string(data_type_) +
                        " with " + std::to_string(num_bytes) +
                        " bytes. The size of the buffer must be a multiple of " +
                        std::to_string(typesz));

  primitive_assembly_dependency_->markPrimitiveAssembliesDirty();
  BufferWrapper::create(data, num_bytes, oom_logging_cb);
  num_items_ = num_bytes / typesz;
}

void IndexBuffer::rebuild(const void* data,
                          uint64_t num_bytes,
                          std::optional<LoggingCallback> oom_logging_cb) {
  auto typesz = getIndexDataTypeByteSize();
  RUNTIME_EX_ASSERT(num_bytes % typesz == 0,
                    "Cannot rebuild an index buffer of type " + to_string(data_type_) +
                        " with " + std::to_string(num_bytes) +
                        " bytes. The size of the buffer must be a multiple of " +
                        std::to_string(typesz));

  primitive_assembly_dependency_->markPrimitiveAssembliesDirty();
  BufferWrapper::rebuild(data, num_bytes, oom_logging_cb);
  num_items_ = num_bytes / typesz;
}

}  // namespace gfx
