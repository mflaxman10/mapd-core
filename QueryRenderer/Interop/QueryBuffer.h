#pragma once

#include <optional>
#include <unordered_map>
#include <unordered_set>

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
  uint64_t getNumUsedBytes(const QueryDataLayoutShPtr& layout_ptr = nullptr) const {
    RUNTIME_EX_ASSERT(!layout_ptr,
                      "getNumUsedBytes() must take no arguments. Perhaps this function "
                      "was meant to be overridden by a derived class");
    return used_bytes_;
  }

  uint64_t getNumBytes() const {
    return (buffer_resource_ ? buffer_resource_->getNumBytes() : 0);
  }
  void setUsedBytes(const uint64_t used_bytes) { used_bytes_ = used_bytes; }
  void reset() { used_bytes_ = 0; }

  gfx::ResourceType getResourceType() const {
    CHECK(buffer_resource_);
    return buffer_resource_->getResourceType();
  }

  gfx::BufferWrapper* getBufferWrapper() const {
    CHECK(buffer_resource_);
    return buffer_resource_.get();
  }

#ifdef HAVE_CUDA
  InteropBufferHandle getCudaHandleForCudaUse(const bool use_all_allocated_bytes = false);
  void unsetCudaHandleForRenderUse();

  InteropBufferHandle getCudaHandlePreQuery(const bool use_all_allocated_bytes = false);
#endif

  void updatePostQuery(const uint64_t num_used_bytes);
  void rebuild(const uint64_t num_bytes);

  operator std::string() const;

 protected:
  gfx::ResourceManager& resource_mgr_;
  gfx::resource_ptr<gfx::BufferWrapper> buffer_resource_;

#ifdef HAVE_CUDA
  void initCudaGraphicsResource();
  void removeCudaGraphicsResource();
  void removeAllCudaGraphicsResources();
#endif

 private:
  bool is_mapped_for_interop_;
  uint64_t used_bytes_;

#ifdef HAVE_CUDA
  CUdeviceptr mapped_interop_ptr_;
  uint64_t mapped_used_bytes_;

  std::unordered_map<CUcontext, CUgraphicsResource> cuda_resource_map_;
  std::unordered_set<CUgraphicsResource> mapped_cuda_resources_;

  CUgraphicsResource getCudaGraphicsResource();

  void mapCudaGraphicsResource(CUgraphicsResource& cuda_gfx_resource);
  void unmapCudaGraphicsResource(const CUgraphicsResource& cuda_gfx_resource);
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

  QueryDataLayoutShPtr getQueryDataLayout() const { return query_data_layout_ptr_; }

  uint64_t getNumBytes() const { return src_interop_buffer_.getNumBytes(); }
  uint64_t getNumUsedBytes(const QueryDataLayoutShPtr& layout_ptr = nullptr) const;
  uint64_t getLayoutOffsetBytes(const QueryDataLayoutShPtr& layout_ptr = nullptr) const;

#ifdef HAVE_CUDA
  InteropBufferHandle getCudaHandleForCudaUse(
      const bool use_all_allocated_bytes = false) {
    return src_interop_buffer_.getCudaHandleForCudaUse(use_all_allocated_bytes);
  }
  void unsetCudaHandleForRenderUse() {
    return src_interop_buffer_.unsetCudaHandleForRenderUse();
  }
  InteropBufferHandle getCudaHandlePreQuery(const bool use_all_allocated_bytes = false) {
    return src_interop_buffer_.getCudaHandlePreQuery(use_all_allocated_bytes);
  }
#endif
  void updatePostQuery(const uint64_t num_used_bytes) {
    src_interop_buffer_.updatePostQuery(num_used_bytes);
  }
  void rebuild(const uint64_t num_bytes) { src_interop_buffer_.rebuild(num_bytes); }
  void reset();

  gfx::ResourceType getResourceType() const {
    return src_interop_buffer_.getResourceType();
  }
  gfx::BufferWrapper* getBufferWrapper() const {
    return src_interop_buffer_.getBufferWrapper();
  }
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

  void create(void* data,
              const uint64_t num_bytes,
              const gfx::BufferLayoutShPtr& layout_ptr);

  void deleteAllQueryDataLayouts();

 protected:
  QueryBuffer src_interop_buffer_;
  QueryDataLayoutShPtr query_data_layout_ptr_;

  template <gfx::BufferType BufferT>
  explicit QueryLayoutBuffer(gfx::ResourceManager& resource_mgr,
                             const uint64_t num_bytes,
                             BufferTypeValidator<BufferT> buffer_validator)
      : src_interop_buffer_(resource_mgr, buffer_validator.buffer_type, num_bytes) {}

  inline gfx::LayoutBuffer* getGfxLayoutBuffer() const {
    return static_cast<gfx::LayoutBuffer*>(src_interop_buffer_.getBufferWrapper());
  }
};

class QueryVertexBuffer : public QueryLayoutBuffer {
 public:
  explicit QueryVertexBuffer(gfx::ResourceManager& resource_mgr,
                             const uint64_t num_bytes = 0);
  ~QueryVertexBuffer() override = default;

  gfx::VertexBuffer* getVertexBufferPtr() const {
    return static_cast<gfx::VertexBuffer*>(src_interop_buffer_.getBufferWrapper());
  }

  uint32_t numVertices(const QueryDataLayoutShPtr& layout_ptr = nullptr) const;
};

class QueryIndexBuffer : public QueryBuffer {
 public:
  explicit QueryIndexBuffer(gfx::ResourceManager& resource_mgr, const uint64_t num_bytes);
  explicit QueryIndexBuffer(gfx::ResourceManager& resource_mgr,
                            const std::vector<uint32_t>& items);
  ~QueryIndexBuffer() = default;

  gfx::IndexBuffer* getIndexBufferPtr() const {
    CHECK(buffer_resource_);
    return static_cast<gfx::IndexBuffer*>(buffer_resource_.get());
  }

  uint32_t numItems() const;
};

class QueryShaderStorageBuffer : public QueryLayoutBuffer {
 public:
  explicit QueryShaderStorageBuffer(gfx::ResourceManager& resource_mgr,
                                    const uint64_t num_bytes = 0);
  ~QueryShaderStorageBuffer() override = default;

  gfx::ShaderStorageBuffer* getShaderStorageBufferPtr() const {
    return static_cast<gfx::ShaderStorageBuffer*>(src_interop_buffer_.getBufferWrapper());
  }
};

class QueryIndirectVbo : public QueryBuffer {
 public:
  explicit QueryIndirectVbo(gfx::ResourceManager& resource_mgr, const uint64_t num_bytes);
  explicit QueryIndirectVbo(gfx::ResourceManager& resource_mgr,
                            const std::vector<gfx::IndirectDrawVertexData>& items);
  ~QueryIndirectVbo() = default;

  gfx::IndirectDrawVertexBuffer* getIndirectVboPtr() const {
    CHECK(buffer_resource_);
    return dynamic_cast<gfx::IndirectDrawVertexBuffer*>(buffer_resource_.get());
  }

  uint32_t numItems() const;
};

class QueryIndirectIbo : public QueryBuffer {
 public:
  explicit QueryIndirectIbo(gfx::ResourceManager& resource_mgr, const uint64_t num_bytes);
  explicit QueryIndirectIbo(gfx::ResourceManager& resource_mgr,
                            const std::vector<gfx::IndirectDrawIndexData>& items);
  ~QueryIndirectIbo() = default;

  gfx::IndirectDrawIndexBuffer* getIndirectIboPtr() const {
    CHECK(buffer_resource_);
    return static_cast<gfx::IndirectDrawIndexBuffer*>(buffer_resource_.get());
  }

  uint32_t numItems() const;
};

}  // namespace QueryRenderer
