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
#include "QueryRenderer/Interop/CudaHandle.h"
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
  enum class BufType { kQueryBuffer = 0, kQueryResultBuffer };

  explicit QueryBuffer(const BufType query_buffer_type = BufType::kQueryBuffer);

  virtual ~QueryBuffer();

  virtual uint64_t getNumUsedBytes(
      const QueryDataLayoutShPtr& layout_ptr = nullptr) const {
    RUNTIME_EX_ASSERT(!layout_ptr,
                      "getNumUsedBytes() must take no arguments. Perhaps this function "
                      "was meant to be overridden by a derived class");
    return used_bytes_;
  }
  uint64_t getNumBytes() const {
    return (buffer_resource_ ? buffer_resource_->getNumBytes() : 0);
  }
  virtual void reset() { used_bytes_ = 0; }

  BufType getType() const { return query_buffer_type_; }
  gfx::ResourceType getResourceType() const {
    CHECK(buffer_resource_);
    return buffer_resource_->getResourceType();
  }

  gfx::BufferWrapper* getBufferWrapper() const {
    CHECK(buffer_resource_);
    return buffer_resource_.get();
  }

  virtual gfx::BufferAttrType getAttributeType(
      const std::string& attr_name,
      const QueryDataLayoutShPtr& layout_ptr = nullptr) const {
    THROW_RUNTIME_EX("QueryBuffer::getAttributeType() is undefined for " +
                     std::to_string(static_cast<int>(getType())));
  }

  virtual gfx::TypeGLSLShPtr getAttributeTypeGLSL(
      const std::string& attr_name,
      const QueryDataLayoutShPtr& layout_ptr = nullptr) const {
    THROW_RUNTIME_EX("QueryBuffer::getAttributeTypeGLSL() is undefined for " +
                     std::to_string(static_cast<int>(getType())));
  }

#ifdef HAVE_CUDA
  CudaHandle getCudaHandleForCudaUse(const bool use_all_allocated_bytes = false);
  void unsetCudaHandleForRenderUse();

  CudaHandle getCudaHandlePreQuery(const bool use_all_allocated_bytes = false);
#endif

  void updatePostQuery(const uint64_t num_used_bytes);

  virtual void rebuild(const uint64_t num_bytes);

  virtual operator std::string() const;

 protected:
  gfx::resource_ptr<gfx::BufferWrapper> buffer_resource_;

  int32_t getGpuId() const;
  void setUsedBytes(const uint64_t used_bytes) { used_bytes_ = used_bytes; }
  std::string printInfo() const;

#ifdef HAVE_CUDA
  void initCudaGraphicsResource();
  void removeCudaGraphicsResource();
  void removeAllCudaGraphicsResources();
#endif

 private:
  BufType query_buffer_type_;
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

class BaseQueryLayoutBuffer : public QueryBuffer {
 public:
  ~BaseQueryLayoutBuffer() override {}

  QueryDataLayoutShPtr getQueryDataLayout() const { return query_data_layout_ptr_; }

 protected:
  explicit BaseQueryLayoutBuffer(
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer)
      : QueryBuffer(query_buffer_type) {}
  void setQueryDataLayout(const QueryDataLayoutShPtr& query_data_layout_ptr) {
    query_data_layout_ptr_ = query_data_layout_ptr;
  }
  void unsetQueryDataLayout() { query_data_layout_ptr_ = nullptr; }

 private:
  QueryDataLayoutShPtr query_data_layout_ptr_;
};

template <typename BufferT, typename LayoutT = gfx::BaseBufferLayout>
class QueryLayoutBuffer : public BaseQueryLayoutBuffer {
 public:
  explicit QueryLayoutBuffer(
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer)
      : BaseQueryLayoutBuffer(query_buffer_type) {}

  ~QueryLayoutBuffer() override {}

  uint64_t getNumUsedBytes(const QueryDataLayoutShPtr& layout_ptr = nullptr) const final {
    CHECK(buffer_resource_ && (!layout_ptr || layout_ptr->hasBeenConverted()));
    return getGLResource()->getLayoutManager().getNumUsedBytes(
        layout_ptr ? layout_ptr->getBufferLayout() : nullptr);
  }
  uint64_t getLayoutOffsetBytes(const QueryDataLayoutShPtr& layout_ptr = nullptr) const {
    CHECK(buffer_resource_ && layout_ptr && layout_ptr->hasBeenConverted());
    return getGLResource()
        ->getLayoutManager()
        .getBufferLayoutData(layout_ptr->getBufferLayout())
        .second;
  }

  void reset() final {
    QueryBuffer::reset();
    deleteAllQueryDataLayouts();
  }

  bool hasAttribute(const std::string& attr_name,
                    const QueryDataLayout* layout_ptr) const {
    CHECK(buffer_resource_ && (!layout_ptr || layout_ptr->hasBeenConverted()));
    return getGLResource()->getLayoutManager().hasAttribute(
        attr_name, (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
  }

  // TODO(croot): Remove this method and use the pointer-based method above instead
  bool hasAttribute(const std::string& attr_name,
                    const QueryDataLayoutShPtr& layout_ptr = nullptr) const {
    return hasAttribute(attr_name, layout_ptr.get());
  }

  bool hasBufferLayout(const QueryDataLayoutShPtr& layout_ptr) const {
    CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
    return getGLResource()->getLayoutManager().hasBufferLayout(
        (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
  }

  gfx::BufferAttrType getAttributeType(
      const std::string& attr_name,
      const QueryDataLayoutShPtr& layout_ptr = nullptr) const final {
    CHECK(buffer_resource_ && (!layout_ptr || layout_ptr->hasBeenConverted()));
    return getGLResource()->getLayoutManager().getAttributeType(
        attr_name, (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
  }

  gfx::TypeGLSLShPtr getAttributeTypeGLSL(
      const std::string& attr_name,
      const QueryDataLayoutShPtr& layout_ptr = nullptr) const final {
    CHECK(buffer_resource_ && (!layout_ptr || layout_ptr->hasBeenConverted()));
    return getGLResource()->getLayoutManager().getAttributeTypeGLSL(
        attr_name, (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
  }

  void setBufferLayout(const std::shared_ptr<LayoutT>& buffer_layout,
                       const uint64_t used_bytes,
                       const uint64_t offset_bytes) {
    uint64_t bytes_per_vertex = buffer_layout->getNumBytesPerItem();
    RUNTIME_EX_ASSERT(
        used_bytes % bytes_per_vertex == 0,
        "QueryLayoutBuffer " + std::to_string(getGpuId()) +
            ": Buffer layout bytes-per-vertex " + std::to_string(bytes_per_vertex) +
            " does not align with the number of used bytes in the buffer: " +
            std::to_string(used_bytes) + ".");

    CHECK(buffer_resource_);
    getGLResource()->getLayoutManager().replaceBufferLayoutAtOffset(
        buffer_layout, used_bytes, offset_bytes);
  }

  void create(void* data,
              const uint64_t num_bytes,
              const std::shared_ptr<LayoutT>& layout_ptr) {
    CHECK(buffer_resource_);
    getGLResource()->createWithLayout(data, num_bytes, layout_ptr);
    setUsedBytes(num_bytes);
  }

  void setQueryDataLayout(const QueryDataLayoutShPtr& query_data_layout_ptr,
                          const uint64_t used_bytes = 0,
                          const uint64_t offset_bytes = 0) {
    CHECK(query_data_layout_ptr && getType() == QueryBuffer::BufType::kQueryResultBuffer);
    BaseQueryLayoutBuffer::setQueryDataLayout(query_data_layout_ptr);
    setBufferLayout(
        query_data_layout_ptr->convertToBufferLayout(), used_bytes, offset_bytes);
  }

  void deleteAllQueryDataLayouts() {
    unsetQueryDataLayout();
    getGLResource()->getLayoutManager().deleteAllBufferLayouts();
  }

 protected:
  BufferT* getGLResource() const {
    CHECK(buffer_resource_);
    return dynamic_cast<BufferT*>(buffer_resource_.get());
  }
};

/**
 * QueryLayoutBuffer specialization for SSBOs
 */
template <>
void QueryLayoutBuffer<gfx::ShaderStorageBuffer, gfx::ShaderBlockLayout>::
    setQueryDataLayout(const QueryDataLayoutShPtr& query_data_layout_ptr,
                       const uint64_t used_bytes,
                       const uint64_t offset_bytes);

class QueryVertexBuffer : public QueryLayoutBuffer<gfx::VertexBuffer> {
 public:
  explicit QueryVertexBuffer(
      gfx::ResourceManager& resource_mgr,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  explicit QueryVertexBuffer(
      gfx::ResourceManager& resource_mgr,
      const uint64_t num_bytes,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  ~QueryVertexBuffer() override;

  gfx::VertexBuffer* getVertexBufferPtr() const { return getGLResource(); }

  int numVertices(const QueryDataLayoutShPtr& layout_ptr = nullptr) const {
    auto buffer_resource = getVertexBufferPtr();
    CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
    return (buffer_resource ? buffer_resource->getLayoutManager().numItems(
                                  layout_ptr ? layout_ptr->getBufferLayout() : nullptr)
                            : 0);
  }

 private:
  gfx::ResourceManager& resource_mgr_;
  void initBuffer(const gfx::BufferAccessType access_type,
                  const gfx::BufferAccessFreq access_freq,
                  const uint64_t num_bytes = 0);
  void destroyBuffer();
};

class QueryResultVertexBuffer : public QueryVertexBuffer {
 public:
  using base_buffer_type = QueryVertexBuffer;
  explicit QueryResultVertexBuffer(
      gfx::ResourceManager& resource_mgr,
      const uint64_t num_bytes,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kDynamic);

  ~QueryResultVertexBuffer() override;
};

class QueryIndexBuffer : public QueryBuffer {
 public:
  explicit QueryIndexBuffer(
      gfx::ResourceManager& resource_mgr,
      const uint64_t num_bytes,
      const gfx::IndexBufferDataType data_type = gfx::IndexBufferDataType::kUnsignedInt,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  explicit QueryIndexBuffer(
      gfx::ResourceManager& resource_mgr,
      const std::vector<uint16_t>& items,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  explicit QueryIndexBuffer(
      gfx::ResourceManager& resource_mgr,
      const std::vector<uint32_t>& items,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  ~QueryIndexBuffer() override;

  gfx::IndexBuffer* getIndexBufferPtr() const {
    CHECK(buffer_resource_);
    return dynamic_cast<gfx::IndexBuffer*>(buffer_resource_.get());
  }

  int32_t numItems() const {
    auto buffer_resource = getIndexBufferPtr();
    return (buffer_resource ? buffer_resource->numItems() : 0);
  }

 private:
  gfx::ResourceManager& resource_mgr_;
  void initBuffer(const gfx::IndexBufferDataType data_type,
                  const gfx::BufferAccessType access_type,
                  const gfx::BufferAccessFreq access_freq,
                  const uint64_t num_bytes);
  void destroyBuffer();
};

class QueryResultIndexBuffer : public QueryIndexBuffer {
 public:
  using base_buffer_type = QueryIndexBuffer;
  explicit QueryResultIndexBuffer(
      gfx::ResourceManager& resource_mgr,
      const uint64_t num_bytes,
      const gfx::IndexBufferDataType data_type = gfx::IndexBufferDataType::kUnsignedInt,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kDynamic);

  ~QueryResultIndexBuffer() override;
};

class QueryShaderStorageBuffer
    : public QueryLayoutBuffer<gfx::ShaderStorageBuffer, gfx::ShaderBlockLayout> {
 public:
  explicit QueryShaderStorageBuffer(
      gfx::ResourceManager& resource_mgr,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  explicit QueryShaderStorageBuffer(
      gfx::ResourceManager& resource_mgr,
      const uint64_t num_bytes,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  ~QueryShaderStorageBuffer() override;

  gfx::ShaderStorageBuffer* getShaderStorageBufferPtr() const {
    CHECK(buffer_resource_);
    return dynamic_cast<gfx::ShaderStorageBuffer*>(buffer_resource_.get());
  }

 private:
  gfx::ResourceManager& resource_mgr_;
  void initBuffer(const gfx::BufferAccessType access_type,
                  const gfx::BufferAccessFreq access_freq,
                  const uint64_t num_bytes = 0);
  void destroyBuffer();
};

class QueryResultShaderStorageBuffer : public QueryShaderStorageBuffer {
 public:
  using base_buffer_type = QueryShaderStorageBuffer;
  explicit QueryResultShaderStorageBuffer(
      gfx::ResourceManager& resource_mgr,
      const uint64_t num_bytes,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kDynamic);

  ~QueryResultShaderStorageBuffer() override;
};

class QueryIndirectVbo : public QueryBuffer {
 public:
  explicit QueryIndirectVbo(
      gfx::ResourceManager& resource_mgr,
      const uint64_t num_bytes,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  explicit QueryIndirectVbo(
      gfx::ResourceManager& resource_mgr,
      const std::vector<gfx::IndirectDrawVertexData>& items,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  ~QueryIndirectVbo() override;

  gfx::IndirectDrawVertexBuffer* getIndirectVboPtr() const {
    CHECK(buffer_resource_);
    return dynamic_cast<gfx::IndirectDrawVertexBuffer*>(buffer_resource_.get());
  }

  uint32_t numItems() const {
    auto buffer_resource = getIndirectVboPtr();
    return (buffer_resource ? buffer_resource->numItems() : 0);
  }

 private:
  gfx::ResourceManager& resource_mgr_;
  void initBuffer(const gfx::BufferAccessType access_type,
                  const gfx::BufferAccessFreq access_freq,
                  const uint64_t num_bytes);
  void destroyBuffer();
};

class QueryResultIndirectVbo : public QueryIndirectVbo {
 public:
  using base_buffer_type = QueryIndirectVbo;
  explicit QueryResultIndirectVbo(
      gfx::ResourceManager& resource_mgr,
      const uint64_t num_bytes,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kDynamic);

  ~QueryResultIndirectVbo() override;
};

class QueryIndirectIbo : public QueryBuffer {
 public:
  explicit QueryIndirectIbo(
      gfx::ResourceManager& resource_mgr,
      const uint64_t num_bytes,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  explicit QueryIndirectIbo(
      gfx::ResourceManager& resource_mgr,
      const std::vector<gfx::IndirectDrawIndexData>& items,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kStatic,
      const QueryBuffer::BufType query_buffer_type = QueryBuffer::BufType::kQueryBuffer);

  ~QueryIndirectIbo() override;

  gfx::IndirectDrawIndexBuffer* getIndirectIboPtr() const {
    CHECK(buffer_resource_);
    return dynamic_cast<gfx::IndirectDrawIndexBuffer*>(buffer_resource_.get());
  }

  uint32_t numItems() const {
    auto buffer_resource = getIndirectIboPtr();
    return (buffer_resource ? buffer_resource->numItems() : 0);
  }

 private:
  gfx::ResourceManager& resource_mgr_;
  void initBuffer(const gfx::BufferAccessType access_type,
                  const gfx::BufferAccessFreq access_freq,
                  const uint64_t num_bytes);
  void destroyBuffer();
};

class QueryResultIndirectIbo : public QueryIndirectIbo {
 public:
  using base_buffer_type = QueryIndirectIbo;
  explicit QueryResultIndirectIbo(
      gfx::ResourceManager& resource_mgr,
      const uint64_t num_bytes,
      const gfx::BufferAccessType access_type = gfx::BufferAccessType::kDeviceLocal,
      const gfx::BufferAccessFreq access_freq = gfx::BufferAccessFreq::kDynamic);

  ~QueryResultIndirectIbo() override;
};

std::string to_string(const QueryBuffer::BufType value);

std::ostream& operator<<(std::ostream&, const QueryBuffer::BufType value);

}  // namespace QueryRenderer
