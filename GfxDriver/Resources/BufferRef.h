#pragma once

#include <vector>

#include "GfxDriver/Resources/Types.h"

namespace gfx {

// Container for referencing a VertexBuffer and offset into the buffer that can
// be passed to standard containers

template <typename T>
struct BufferRef {
  // Support all construction except default construction as we don't want an
  // empty VertexBuffer reference. Can be constructed with via initializer_list
  BufferRef(const T& buffer) : buffer{buffer}, offset_bytes{0u} {}
  BufferRef(const T& buffer, uint64_t offset_bytes)
      : buffer{buffer}, offset_bytes{offset_bytes} {}
  BufferRef(const BufferRef&) = default;
  BufferRef(BufferRef&&) = default;
  BufferRef& operator=(const BufferRef&) = default;
  BufferRef& operator=(BufferRef&&) = default;

  // Reference to the TBuffer
  std::reference_wrapper<const T> buffer;

  // Offset in bytes into the base Buffer where the data begins
  uint64_t offset_bytes;
};

using VertexBufferRef = BufferRef<VertexBuffer>;
using IndexBufferRef = BufferRef<IndexBuffer>;
using IndirectDrawVertexBufferRef = BufferRef<IndirectDrawVertexBuffer>;
using IndirectDrawIndexBufferRef = BufferRef<IndirectDrawIndexBuffer>;

using VertexBufferRefs = std::vector<VertexBufferRef>;

}  // namespace gfx
