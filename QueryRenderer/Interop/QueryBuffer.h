#pragma once

#ifdef HAVE_CUDA
#include <cuda.h>
#endif  // HAVE_CUDA

#include "GfxDriver/Resources/IndexBuffer.h"
#include "GfxDriver/Resources/IndirectDrawBuffer.h"
#include "GfxDriver/Resources/ShaderBlockLayout.h"
#include "GfxDriver/Resources/ShaderStorageBuffer.h"
#include "GfxDriver/Resources/VertexBuffer.h"
#include "QueryRenderer/Interop/InteropBufferHandle.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/Types.h"
#include "Shared/ShapeDrawData.h"

namespace QueryRenderer {

struct PolyTableByteData {
  // NOTE: the need for the std::optional below is in the case of the poly table cache.
  // When certain buffers of the cache don't need to be updated, then no values are
  // provided and the cache buffers aren't changed. When the poly cache is fully removed,
  // the std::optional types here can be removed.
  std::optional<uint64_t> num_vertex_bytes = std::nullopt;
  std::optional<uint64_t> num_line_indirect_draw_bytes = std::nullopt;
  std::optional<uint64_t> num_poly_indirect_draw_bytes = std::nullopt;
  std::optional<uint64_t> num_bounds_indirect_draw_bytes = std::nullopt;
  std::optional<uint64_t> num_ssbo_bytes = std::nullopt;
};

struct PolyTableDataInfo {
  uint32_t num_vertices = 0;
  uint32_t num_lines = 0;
  uint32_t num_polys = 0;
  uint32_t num_bounds = 0;
  uint64_t num_ssbo_bytes = 0;
};

struct PolyTableLayoutInfo {
  QueryDataLayoutShPtr vboLayout;
  QueryDataLayoutShPtr ssboLayout;
};

struct LineTableByteData {
  uint64_t num_vertex_bytes = 0;
  uint64_t num_index_buffer_bytes = 0;
  uint64_t num_ssbo_bytes = 0;
  uint64_t num_indirect_vertex_bytes = 0;
  uint64_t num_indirect_index_bytes = 0;
};

struct LineTableDataInfo {
  uint32_t num_vertices = 0;
  uint32_t num_indices = 0;
  uint32_t num_line_segments = 0;
  uint64_t num_ssbo_bytes = 0;
};

class QueryBuffer {
 public:
  explicit QueryBuffer(gfx::ResourceManager& resource_mgr,
                       const gfx::BufferType buffer_type,
                       const uint64_t num_bytes);
  ~QueryBuffer();

  int32_t getGpuId() const;
  gfx::ResourceType getResourceType() const;
  uint64_t getNumUsedBytes(const QueryDataLayoutShPtr& layout_ptr = nullptr) const;
  uint64_t getNumBytes() const;
  void setUsedBytes(const uint64_t mapped_used_bytes);
  void rebuild(const uint64_t num_bytes);
  void reset();

  const gfx::BufferWrapper* getBufferWrapper() const;
  gfx::BufferWrapper* getBufferWrapper();

  InteropBufferHandle getHandleForInteropUse(const bool use_all_allocated_bytes = false);
  void releaseHandleForRenderUse();
  void updateMappedBytesUsedPostQuery(const uint64_t num_used_bytes);

  operator std::string() const;

 protected:
  gfx::ResourceManager& resource_mgr_;
  gfx::resource_ptr<gfx::BufferWrapper> buffer_resource_;

 private:
  InteropBufferHandle mapped_buffer_handle_;
  uint64_t mapped_used_byte_size_;

#ifdef HAVE_CUDA
  CUcontext cuda_resource_ctx_;
  CUgraphicsResource cuda_gfx_resource_;
  void initCudaGraphicsResource();
  void removeCudaGraphicsResource();
#endif  // HAVE_CUDA
};

class QueryLayoutBuffer {
 public:
  template <gfx::BufferType BufferT>
  struct BufferTypeValidator {
    static_assert(gfx::is_layout_compatible_buffer(BufferT));
    static constexpr gfx::BufferType buffer_type = BufferT;
  };

  QueryLayoutBuffer() = delete;
  virtual ~QueryLayoutBuffer() = default;

  QueryDataLayoutShPtr getQueryDataLayout() const;

  uint64_t getNumBytes() const;
  uint64_t getNumUsedBytes(const QueryDataLayoutShPtr& layout_ptr = nullptr) const;
  uint64_t getLayoutOffsetBytes(const QueryDataLayoutShPtr& layout_ptr = nullptr) const;

  InteropBufferHandle getHandleForInteropUse(const bool use_all_allocated_bytes = false);
  void releaseHandleForRenderUse();
  void updateMappedBytesUsedPostQuery(const uint64_t num_used_bytes);
  void rebuild(const uint64_t num_bytes);
  void reset();

  gfx::ResourceType getResourceType() const;
  const gfx::BufferWrapper* getBufferWrapper() const;
  bool hasAttribute(const std::string& attr_name,
                    const QueryDataLayout* layout_ptr = nullptr) const;
  bool hasBufferLayout(const QueryDataLayoutShPtr& layout_ptr) const;

  gfx::BufferAttrType getAttributeType(
      const std::string& attr_name,
      const QueryDataLayoutShPtr& layout_ptr = nullptr) const;
  gfx::TypeGLSLShPtr getAttributeTypeGLSL(
      const std::string& attr_name,
      const QueryDataLayoutShPtr& layout_ptr = nullptr) const;

  void setQueryDataLayout(const QueryDataLayoutShPtr& query_data_layout_ptr,
                          const uint64_t used_bytes = 0,
                          const uint64_t offset_bytes = 0);

  void deleteAllQueryDataLayouts();

  gfx::BufferLayoutManager& getLayoutManager() const;

 protected:
  QueryBuffer src_interop_buffer_;
  QueryDataLayoutShPtr query_data_layout_ptr_;

  template <gfx::BufferType BufferT>
  explicit QueryLayoutBuffer(gfx::ResourceManager& resource_mgr,
                             const uint64_t num_bytes,
                             BufferTypeValidator<BufferT> buffer_validator)
      : src_interop_buffer_(resource_mgr, buffer_validator.buffer_type, num_bytes) {}

  template <gfx::BufferType BufferT>
  explicit QueryLayoutBuffer(gfx::ResourceManager& resource_mgr,
                             void* data,
                             const uint64_t num_bytes,
                             const gfx::BufferLayoutShPtr& layout_ptr,
                             BufferTypeValidator<BufferT> buffer_validator)
      : src_interop_buffer_(resource_mgr, buffer_validator.buffer_type, 0) {
    auto* layout_buffer =
        static_cast<gfx::LayoutBuffer*>(src_interop_buffer_.getBufferWrapper());
    layout_buffer->createWithLayout(data, num_bytes, layout_ptr);
  }

  // const gfx::LayoutBuffer* getGfxLayoutBuffer() const;
};

class QueryVertexBuffer : public QueryLayoutBuffer {
 public:
  explicit QueryVertexBuffer(gfx::ResourceManager& resource_mgr,
                             const uint64_t num_bytes = 0);

  explicit QueryVertexBuffer(gfx::ResourceManager& resource_mgr,
                             void* data,
                             const uint64_t num_bytes,
                             const gfx::BufferLayoutShPtr& layout_ptr);

  ~QueryVertexBuffer() override = default;

  const gfx::VertexBuffer* getVertexBufferPtr() const;

  uint32_t numVertices(const QueryDataLayoutShPtr& layout_ptr = nullptr) const;
  void updateSubDataWithLayout(const void* data,
                               const uint64_t num_bytes,
                               const uint64_t offset_bytes,
                               const gfx::BufferLayoutShPtr& layout);
};

class QueryIndexBuffer : public QueryBuffer {
 public:
  explicit QueryIndexBuffer(gfx::ResourceManager& resource_mgr, const uint64_t num_bytes);
  explicit QueryIndexBuffer(gfx::ResourceManager& resource_mgr,
                            const std::vector<uint32_t>& items);
  ~QueryIndexBuffer() = default;

  const gfx::IndexBuffer* getIndexBufferPtr() const;

  uint32_t numItems() const;
};

class QueryShaderStorageBuffer : public QueryLayoutBuffer {
 public:
  explicit QueryShaderStorageBuffer(gfx::ResourceManager& resource_mgr,
                                    const uint64_t num_bytes = 0);

  explicit QueryShaderStorageBuffer(gfx::ResourceManager& resource_mgr,
                                    void* data,
                                    const uint64_t num_bytes,
                                    const gfx::BufferLayoutShPtr& layout_ptr);

  ~QueryShaderStorageBuffer() override = default;

  const gfx::ShaderStorageBuffer* getShaderStorageBufferPtr() const;
};

class QueryIndirectVbo : public QueryBuffer {
 public:
  explicit QueryIndirectVbo(gfx::ResourceManager& resource_mgr, const uint64_t num_bytes);
  explicit QueryIndirectVbo(gfx::ResourceManager& resource_mgr,
                            const std::vector<gfx::IndirectDrawVertexData>& items);
  ~QueryIndirectVbo() = default;

  const gfx::IndirectDrawVertexBuffer* getIndirectVboPtr() const;

  uint32_t numItems() const;
};

class QueryIndirectIbo : public QueryBuffer {
 public:
  explicit QueryIndirectIbo(gfx::ResourceManager& resource_mgr, const uint64_t num_bytes);
  explicit QueryIndirectIbo(gfx::ResourceManager& resource_mgr,
                            const std::vector<gfx::IndirectDrawIndexData>& items);
  ~QueryIndirectIbo() = default;

  const gfx::IndirectDrawIndexBuffer* getIndirectIboPtr() const;

  uint32_t numItems() const;
};

}  // namespace QueryRenderer
