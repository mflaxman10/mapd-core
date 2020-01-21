#include "GfxDriver/Resources/IndexBuffer.h"

namespace GfxDriver {

IndexBuffer::IndexBuffer(resource_ptr<Buffer> buffer, IndexBufferDataType data_type)
    : BufferWrapper(std::move(buffer)), data_type_(data_type), num_items_(0) {}

IndexBuffer::IndexBuffer(resource_ptr<Buffer> buffer, const std::vector<uint16_t>& items)
    : IndexBuffer(std::move(buffer), IndexBufferDataType::kUnsignedShort) {
  create(items);
}

IndexBuffer::IndexBuffer(resource_ptr<Buffer> buffer, const std::vector<uint32_t>& items)
    : IndexBuffer(std::move(buffer), IndexBufferDataType::kUnsignedInt) {
  create(items);
}

IndexBuffer::~IndexBuffer() {
  BufferWrapper::cleanupResource();
}

uint32_t IndexBuffer::getIndexDataTypeByteSize() const {
  switch (data_type_) {
    case IndexBufferDataType::kUnsignedShort:
      return 2;
    case IndexBufferDataType::kUnsignedInt:
      return 4;
  }
  return 0;
}

void IndexBuffer::makeEmpty() {
  num_items_ = 0;
  BufferWrapper::makeEmpty();
  PrimitiveAssemblyDependency::removeAllDependents();
}

void IndexBuffer::create(const void* data, uint64_t num_bytes) {
  auto typesz = getIndexDataTypeByteSize();
  RUNTIME_EX_ASSERT(num_bytes % typesz == 0,
                    "Cannot allocate an index buffer of type " + to_string(data_type_) +
                        " with " + std::to_string(num_bytes) +
                        " bytes. The size of the buffer must be a multiple of " +
                        std::to_string(typesz));

  markPrimitiveAssembliesDirty();
  BufferWrapper::create(data, num_bytes);
  num_items_ = num_bytes / typesz;
}

void IndexBuffer::create(const std::vector<uint16_t>& indices) {
  RUNTIME_EX_ASSERT(data_type_ == IndexBufferDataType::kUnsignedShort,
                    "Cannot set data of type " +
                        to_string(IndexBufferDataType::kUnsignedShort) +
                        " for an index buffer of type: " + to_string(data_type_) + ".");
  markPrimitiveAssembliesDirty();
  BufferWrapper::create(&indices[0], indices.size() * 2);
  num_items_ = indices.size();
}

void IndexBuffer::create(const std::vector<uint32_t>& indices) {
  RUNTIME_EX_ASSERT(data_type_ == IndexBufferDataType::kUnsignedInt,
                    "Cannot set data of type " +
                        to_string(IndexBufferDataType::kUnsignedInt) +
                        " for an index buffer of type: " + to_string(data_type_) + ".");
  markPrimitiveAssembliesDirty();
  BufferWrapper::create(&indices[0], indices.size() * 4);
  num_items_ = indices.size();
}

}  // namespace GfxDriver
