#pragma once

#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"
#include "GfxDriver/Resources/BufferWrapper.h"
#include "GfxDriver/TypeGLSL.h"

namespace GfxDriver {

class IndexBuffer : public PrimitiveAssemblyDependency, public BufferWrapper {
 public:
  explicit IndexBuffer(resource_ptr<Buffer> buffer,
                       IndexBufferDataType data_type = IndexBufferDataType::kUnsignedInt);
  explicit IndexBuffer(resource_ptr<Buffer> buffer, const std::vector<uint16_t>& items);
  explicit IndexBuffer(resource_ptr<Buffer> buffer, const std::vector<uint32_t>& items);

  ~IndexBuffer() override;

  uint32_t numItems() const { return num_items_; }

  IndexBufferDataType getIndexDataType() const { return data_type_; }
  uint32_t getIndexDataTypeByteSize() const;

  void create(const void* data, uint64_t num_bytes) final;
  void create(const std::vector<uint16_t>& indices);
  void create(const std::vector<uint32_t>& indices);

  void makeEmpty() final;

 private:
  IndexBufferDataType data_type_;
  uint32_t num_items_;
};

}  // namespace GfxDriver
