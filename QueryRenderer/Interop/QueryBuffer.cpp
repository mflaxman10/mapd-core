#include "QueryRenderer/Interop/QueryBuffer.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/InteropBufferManager.h"
#include "Shared/scope.h"

namespace QueryRenderer {

namespace {
constexpr gfx::InteropType get_interop_type() {
#ifdef HAVE_CUDA
  return gfx::InteropType::kExternalProprietaryApi;
#else
  return gfx::InteropType::kHostDevice;
#endif  // HAVE_CUDA
}
}  // namespace

QueryBuffer::QueryBuffer(gfx::InteropBufferManager& interop_buffer_mgr,
                         const gfx::BufferType buffer_type,
                         const uint64_t num_bytes)
    : interop_buffer_mgr_{interop_buffer_mgr}
    , mappable_buffer_(interop_buffer_mgr.createInteropMappableBuffer(
          "QueryBuffer (" + to_string(buffer_type) + ")",
          {get_interop_type(),
           buffer_type,
           num_bytes,
           // cause QueryVertexBuffer (only) to be enabled for SSBO
           // binding to enable compute-shader QOB init
           // @TODO(se/scb) allow this to be specified more elegantly
           // from QueryVertexBuffer (requires a bigger API change)
           buffer_type == gfx::BufferType::kVertexBuffer
               ? gfx::BufferUsageBits::kStorageBufferBit |
                     gfx::BufferUsageBits::kTransferDestBit
               : gfx::BufferUsageBits::kNone})) {
  CHECK(mappable_buffer_);
}

QueryBuffer::~QueryBuffer() {
  if (mapped_buffer_) {
    mappable_buffer_ = interop_buffer_mgr_.unmapBuffer(mapped_buffer_);
  }

  if (mappable_buffer_) {
    interop_buffer_mgr_.destroyInteropMappableBuffer(std::move(mappable_buffer_));
  }
}

int32_t QueryBuffer::getGpuId() const {
  return getBufferWrapper()->getDeviceContext().getGpuId();
}

InteropMappedBufferDescriptor QueryBuffer::getHandleForInteropUse() {
  if (mapped_buffer_) {
    return mapped_buffer_->descriptor;
  }
  mapped_buffer_ = interop_buffer_mgr_.mapBuffer(mappable_buffer_);
  return mapped_buffer_->descriptor;
}

void QueryBuffer::unmap() {
  if (!mapped_buffer_) {
    return;
  }
  mappable_buffer_ = interop_buffer_mgr_.unmapBuffer(mapped_buffer_);
}

gfx::ResourceType QueryBuffer::getResourceType() const {
  return getBufferWrapper()->getResourceType();
}

bool QueryBuffer::isMapped() const {
  return mapped_buffer_ != nullptr;
}

uint64_t QueryBuffer::getNumBytes() const {
  return getBufferWrapper()->getNumBytes();
}

void QueryBuffer::rebuild(const uint64_t num_bytes) {
  if (mapped_buffer_) {
    mappable_buffer_ = interop_buffer_mgr_.unmapBuffer(mapped_buffer_);
  }
  mappable_buffer_->getSourceBuffer().rebuild(nullptr, num_bytes);
}

const gfx::BufferWrapper* QueryBuffer::getBufferWrapper() const {
  if (mapped_buffer_) {
    return &(mapped_buffer_->getSourceBuffer());
  }
  return &(mappable_buffer_->getSourceBuffer());
}

gfx::BufferWrapper* QueryBuffer::getBufferWrapper() {
  CHECK(mappable_buffer_);
  return &(mappable_buffer_->getSourceBuffer());
}

QueryDataLayoutShPtr QueryLayoutBuffer::getQueryDataLayout() const {
  return query_data_layout_ptr_;
}

uint64_t QueryLayoutBuffer::getNumBytes() const {
  return src_interop_buffer_.getNumBytes();
}

uint64_t QueryLayoutBuffer::getNumUsedBytes(
    const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
  return getLayoutManager().getNumUsedBytes(layout_ptr ? layout_ptr->getBufferLayout()
                                                       : nullptr);
}

uint64_t QueryLayoutBuffer::getLayoutOffsetBytes(
    const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(layout_ptr && layout_ptr->hasBeenConverted());
  return getLayoutManager().getBufferLayoutData(layout_ptr->getBufferLayout()).second;
}

InteropMappedBufferDescriptor QueryLayoutBuffer::getHandleForInteropUse() {
  return src_interop_buffer_.getHandleForInteropUse();
}

void QueryLayoutBuffer::unmap() {
  src_interop_buffer_.unmap();
}

void QueryLayoutBuffer::rebuild(const uint64_t num_bytes) {
  src_interop_buffer_.rebuild(num_bytes);
}

void QueryLayoutBuffer::reset() {
  deleteAllQueryDataLayouts();
}

gfx::ResourceType QueryLayoutBuffer::getResourceType() const {
  return src_interop_buffer_.getResourceType();
}

bool QueryLayoutBuffer::isMapped() const {
  return src_interop_buffer_.isMapped();
}

const gfx::BufferWrapper* QueryLayoutBuffer::getBufferWrapper() const {
  return src_interop_buffer_.getBufferWrapper();
}

bool QueryLayoutBuffer::hasAttribute(const std::string& attr_name,
                                     const QueryDataLayout* layout_ptr) const {
  CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
  return getLayoutManager().hasAttribute(
      attr_name, (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
}

bool QueryLayoutBuffer::hasBufferLayout(const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
  return getLayoutManager().hasBufferLayout(
      (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
}

gfx::BufferAttrType QueryLayoutBuffer::getAttributeType(
    const std::string& attr_name,
    const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
  return getLayoutManager().getAttributeType(
      attr_name, (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
}

gfx::TypeGLSLShPtr QueryLayoutBuffer::getAttributeTypeGLSL(
    const std::string& attr_name,
    const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
  return getLayoutManager().getAttributeTypeGLSL(
      attr_name, (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
}

void QueryLayoutBuffer::setQueryDataLayout(
    const QueryDataLayoutShPtr& query_data_layout_ptr,
    const uint64_t used_bytes,
    const uint64_t offset_bytes) {
  CHECK(query_data_layout_ptr);

  // TODO(croot): the runtime logic based on buffer type could be pushed down a level or
  // two. For example, we could collapse QueryDataLayout::convertToBufferLayout &
  // QueryDataLayout::convertToSSBOLayout into a single method that takes the intended
  // cosumer buffer type as an argument and that could do the appropriate conversion on
  // the fly instead of here.
  gfx::BufferLayoutShPtr gfx_compatible_layout;
  const auto buffer_type = getBufferWrapper()->getType();
  if (buffer_type == gfx::BufferType::kVertexBuffer) {
    gfx_compatible_layout = query_data_layout_ptr->convertToBufferLayout();
  } else {
    CHECK(buffer_type == gfx::BufferType::kShaderStorageBuffer ||
          buffer_type == gfx::BufferType::kUniformBuffer)
        << buffer_type;
    gfx_compatible_layout = query_data_layout_ptr->convertToSSBOLayout();
  }

  uint64_t bytes_per_vertex = gfx_compatible_layout->getNumBytesPerItem();
  RUNTIME_EX_ASSERT(
      used_bytes % bytes_per_vertex == 0,
      "QueryLayoutBuffer " + std::to_string(src_interop_buffer_.getGpuId()) +
          ": Buffer layout bytes-per-vertex " + std::to_string(bytes_per_vertex) +
          " does not align with the number of used bytes in the buffer: " +
          std::to_string(used_bytes) + ".");

  getLayoutManagerInternal().replaceBufferLayoutAtOffset(
      gfx_compatible_layout, used_bytes, offset_bytes);
  query_data_layout_ptr_ = query_data_layout_ptr;
}

void QueryLayoutBuffer::deleteAllQueryDataLayouts() {
  query_data_layout_ptr_ = nullptr;
  getLayoutManagerInternal().deleteAllBufferLayouts();
}

const gfx::BufferLayoutManager& QueryLayoutBuffer::getLayoutManager() const {
  return static_cast<const gfx::LayoutBuffer*>(src_interop_buffer_.getBufferWrapper())
      ->getLayoutManager();
}

gfx::BufferLayoutManager& QueryLayoutBuffer::getLayoutManagerInternal() {
  return static_cast<const gfx::LayoutBuffer*>(getBufferWrapper())->getLayoutManager();
}

QueryVertexBuffer::QueryVertexBuffer(gfx::InteropBufferManager& interop_buffer_mgr,
                                     const uint64_t num_bytes)
    : QueryLayoutBuffer(
          interop_buffer_mgr,
          num_bytes,
          QueryLayoutBuffer::BufferTypeValidator<gfx::BufferType::kVertexBuffer>()) {}

QueryVertexBuffer::QueryVertexBuffer(gfx::InteropBufferManager& interop_buffer_mgr,
                                     void* data,
                                     const uint64_t num_bytes,
                                     const gfx::BufferLayoutShPtr& layout_ptr)
    : QueryLayoutBuffer(
          interop_buffer_mgr,
          data,
          num_bytes,
          layout_ptr,
          QueryLayoutBuffer::BufferTypeValidator<gfx::BufferType::kVertexBuffer>()) {}

gfx::VertexBuffer* QueryVertexBuffer::unmapForDraw() {
  unmap();
  return static_cast<gfx::VertexBuffer*>(src_interop_buffer_.getBufferWrapper());
}

uint32_t QueryVertexBuffer::numVertices(const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
  return getLayoutManager().numItems(layout_ptr ? layout_ptr->getBufferLayout()
                                                : nullptr);
}

void QueryVertexBuffer::updateSubDataWithLayout(const void* data,
                                                const uint64_t num_bytes,
                                                const uint64_t offset_bytes,
                                                const gfx::BufferLayoutShPtr& layout) {
  auto* vbo = static_cast<gfx::VertexBuffer*>(src_interop_buffer_.getBufferWrapper());
  vbo->updateSubDataWithLayout(data, num_bytes, offset_bytes, layout);
}

QueryIndexBuffer::QueryIndexBuffer(gfx::InteropBufferManager& interop_buffer_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(interop_buffer_mgr, gfx::BufferType::kIndexBuffer, 0) {
  auto* source_buffer = getBufferWrapper();
  CHECK_EQ(source_buffer->getType(), gfx::BufferType::kIndexBuffer);
  auto& index_buffer = static_cast<gfx::IndexBuffer&>(*source_buffer);
  index_buffer.create(nullptr, num_bytes);
}

QueryIndexBuffer::QueryIndexBuffer(gfx::InteropBufferManager& interop_buffer_mgr,
                                   const std::vector<uint32_t>& items)
    : QueryBuffer(interop_buffer_mgr, gfx::BufferType::kIndexBuffer, 0) {
  auto* source_buffer = getBufferWrapper();
  CHECK_EQ(source_buffer->getType(), gfx::BufferType::kIndexBuffer);
  auto& index_buffer = static_cast<gfx::IndexBuffer&>(*source_buffer);
  index_buffer.create(items);
}

gfx::IndexBuffer* QueryIndexBuffer::unmapForDraw() {
  if (isMapped()) {
    unmap();
  }
  return static_cast<gfx::IndexBuffer*>(getBufferWrapper());
}

uint32_t QueryIndexBuffer::numItems() const {
  auto* buffer_resource = static_cast<const gfx::IndexBuffer*>(getBufferWrapper());
  return (buffer_resource ? buffer_resource->numItems() : 0);
}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(
    gfx::InteropBufferManager& interop_buffer_mgr,
    const uint64_t num_bytes)
    : QueryLayoutBuffer(interop_buffer_mgr,
                        num_bytes,
                        QueryLayoutBuffer::BufferTypeValidator<
                            gfx::BufferType::kShaderStorageBuffer>()) {}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(
    gfx::InteropBufferManager& interop_buffer_mgr,
    void* data,
    const uint64_t num_bytes,
    const gfx::BufferLayoutShPtr& layout_ptr)
    : QueryLayoutBuffer(interop_buffer_mgr,
                        data,
                        num_bytes,
                        layout_ptr,
                        QueryLayoutBuffer::BufferTypeValidator<
                            gfx::BufferType::kShaderStorageBuffer>()) {}

gfx::ShaderStorageBuffer* QueryShaderStorageBuffer::unmapForDraw() {
  unmap();
  return static_cast<gfx::ShaderStorageBuffer*>(src_interop_buffer_.getBufferWrapper());
}

QueryIndirectVbo::QueryIndirectVbo(gfx::InteropBufferManager& interop_buffer_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(interop_buffer_mgr,
                  gfx::BufferType::kIndirectDrawVertexBuffer,
                  num_bytes) {}

QueryIndirectVbo::QueryIndirectVbo(gfx::InteropBufferManager& interop_buffer_mgr,
                                   const std::vector<gfx::IndirectDrawVertexData>& items)
    : QueryBuffer(interop_buffer_mgr, gfx::BufferType::kIndirectDrawVertexBuffer, 0) {
  auto* source_buffer = getBufferWrapper();
  CHECK_EQ(source_buffer->getType(), gfx::BufferType::kIndirectDrawVertexBuffer);
  auto& indirect_vbo = static_cast<gfx::IndirectDrawVertexBuffer&>(*source_buffer);
  indirect_vbo.create(items);
}

gfx::IndirectDrawVertexBuffer* QueryIndirectVbo::unmapForDraw() {
  if (isMapped()) {
    unmap();
  }
  return static_cast<gfx::IndirectDrawVertexBuffer*>(getBufferWrapper());
}

uint32_t QueryIndirectVbo::numItems() const {
  auto const* buffer_resource =
      static_cast<const gfx::IndirectDrawVertexBuffer*>(getBufferWrapper());
  return (buffer_resource ? buffer_resource->numItems() : 0);
}

QueryIndirectIbo::QueryIndirectIbo(gfx::InteropBufferManager& interop_buffer_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(interop_buffer_mgr,
                  gfx::BufferType::kIndirectDrawIndexBuffer,
                  num_bytes) {}

QueryIndirectIbo::QueryIndirectIbo(gfx::InteropBufferManager& interop_buffer_mgr,
                                   const std::vector<gfx::IndirectDrawIndexData>& items)
    : QueryBuffer(interop_buffer_mgr, gfx::BufferType::kIndirectDrawIndexBuffer, 0) {
  auto* source_buffer = getBufferWrapper();
  CHECK_EQ(source_buffer->getType(), gfx::BufferType::kIndirectDrawIndexBuffer);
  auto& indirect_ibo = static_cast<gfx::IndirectDrawIndexBuffer&>(*source_buffer);
  indirect_ibo.create(items);
}

gfx::IndirectDrawIndexBuffer* QueryIndirectIbo::unmapForDraw() {
  if (isMapped()) {
    unmap();
  }
  return static_cast<gfx::IndirectDrawIndexBuffer*>(getBufferWrapper());
}

uint32_t QueryIndirectIbo::numItems() const {
  auto const* buffer_resource =
      static_cast<const gfx::IndirectDrawIndexBuffer*>(getBufferWrapper());
  return (buffer_resource ? buffer_resource->numItems() : 0);
}

}  // namespace QueryRenderer
