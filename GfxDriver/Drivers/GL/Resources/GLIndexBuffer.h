#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLBaseBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/TypeGL.h"
#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"

namespace GfxDriver {
namespace GL {

class GLIndexBuffer : public PrimitiveAssemblyDependency, public GLBaseBuffer {
 public:
  enum class IndexType {
    kUnsignedShort = static_cast<int32_t>(gl::GL_UNSIGNED_SHORT),
    kUnsignedInt = static_cast<int32_t>(gl::GL_UNSIGNED_INT)
  };

  explicit GLIndexBuffer(const DeviceContext& deviceCtx,
                         IndexType indexType = IndexType::kUnsignedInt,
                         BufferAccessType accessType = BufferAccessType::kHostVisible,
                         BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  explicit GLIndexBuffer(const DeviceContext& deviceCtx,
                         uint64_t numBytes,
                         IndexType indexType = IndexType::kUnsignedInt,
                         BufferAccessType accessType = BufferAccessType::kHostVisible,
                         BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  explicit GLIndexBuffer(const DeviceContext& deviceCtx,
                         const std::vector<uint16_t>& items,
                         BufferAccessType accessType = BufferAccessType::kHostVisible,
                         BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  explicit GLIndexBuffer(const DeviceContext& deviceCtx,
                         const std::vector<uint32_t>& items,
                         BufferAccessType accessType = BufferAccessType::kHostVisible,
                         BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  ~GLIndexBuffer() override;

  IndexType getIndexType() const { return _indexType; }
  uint32_t numItems() const { return _numItems; }
  uint32_t getIndexTypeByteSize() const;

  void create(const void* data, uint64_t numBytes) final;
  void create(const std::vector<uint16_t>& indices);
  void create(const std::vector<uint32_t>& indices);

 private:
  void _makeEmpty() final;

  IndexType _indexType;
  uint32_t _numItems;
};

std::string to_string(const GLIndexBuffer::IndexType value);

}  // namespace GL
}  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os,
                         const GfxDriver::GL::GLIndexBuffer::IndexType value);
