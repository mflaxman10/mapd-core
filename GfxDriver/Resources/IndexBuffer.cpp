#include "GfxDriver/Resources/IndexBuffer.h"

namespace gfx {

IndexBuffer::IndexBuffer(resource_ptr<Buffer> buffer, IndexBufferDataType data_type)
    : BufferWrapper(std::move(buffer)), data_type_(data_type), num_items_(0) {}

void IndexBuffer::create(const void* data,
                         uint64_t num_bytes,
                         std::optional<oom_logging_callback> oom_logging_cb) {
  auto typesz = getIndexDataTypeByteSize();
  RUNTIME_EX_ASSERT(num_bytes % typesz == 0,
                    "Cannot allocate an index buffer of type " + to_string(data_type_) +
                        " with " + std::to_string(num_bytes) +
                        " bytes. The size of the buffer must be a multiple of " +
                        std::to_string(typesz));

  markPrimitiveAssembliesDirty();
  BufferWrapper::create(data, num_bytes, oom_logging_cb);
  num_items_ = num_bytes / typesz;
}

void IndexBuffer::rebuild(const void* data,
                          uint64_t num_bytes,
                          std::optional<oom_logging_callback> oom_logging_cb) {
  auto typesz = getIndexDataTypeByteSize();
  RUNTIME_EX_ASSERT(num_bytes % typesz == 0,
                    "Cannot rebuild an index buffer of type " + to_string(data_type_) +
                        " with " + std::to_string(num_bytes) +
                        " bytes. The size of the buffer must be a multiple of " +
                        std::to_string(typesz));

  markPrimitiveAssembliesDirty();
  BufferWrapper::rebuild(data, num_bytes, oom_logging_cb);
  num_items_ = num_bytes / typesz;
}

}  // namespace gfx
