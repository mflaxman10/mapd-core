#include "QueryRenderer/Interop/QueryBuffer.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/ImportedBufferManager.h"
#include "Shared/scope.h"

namespace QueryRenderer {

//
// QueryBuffer
//

QueryBuffer::QueryBuffer(gfx::ImportedBufferManager& imported_buffer_mgr,
                         const gfx::BufferType buffer_type,
                         const uint64_t num_bytes)
    : imported_buffer_mgr_{imported_buffer_mgr} {
  create(buffer_type, num_bytes);
}

QueryBuffer::~QueryBuffer() {
  destroy();
}

void QueryBuffer::create(const gfx::BufferType buffer_type, const uint64_t num_bytes) {
  // buffer create info
  gfx::BufferCreateInfo ci;
  ci.buffer_type = buffer_type;
  ci.size = num_bytes;
  // cause QueryVertexBuffer (only) to be enabled for SSBO
  // binding to enable compute-shader QOB init
  // @TODO(se/scb) allow this to be specified more elegantly
  // from QueryVertexBuffer (requires a bigger API change)
  ci.usage = buffer_type == gfx::BufferType::kVertexBuffer
                 ? gfx::BufferUsageBits::kStorageBufferBit
                 : gfx::BufferUsageBits::kNone;

  // create the buffer
  buffers_and_descriptor_ = imported_buffer_mgr_.createImportedBuffer(
      "QueryBuffer (" + to_string(buffer_type) + ")", ci);
}

void QueryBuffer::destroy() {
  imported_buffer_mgr_.destroyImportedBuffer(std::move(buffers_and_descriptor_));
}

int32_t QueryBuffer::getGpuId() const {
  return getBufferWrapper()->getDeviceContext().getGpuId();
}

BufferMemoryDescriptor QueryBuffer::getBufferMemoryDescriptor() {
  return buffers_and_descriptor_.descriptor;
}

void QueryBuffer::unmap() {
  // @TODO remove if OK to leave the host-visible buffer mapped all the time
}

gfx::ResourceType QueryBuffer::getResourceType() const {
  return getBufferWrapper()->getResourceType();
}

bool QueryBuffer::isMapped() const {
  // @TODO remove if OK to leave the host-visible buffer mapped all the time
  return true;
}

uint64_t QueryBuffer::getNumBytes() const {
  return getBufferWrapper()->getNumBytes();
}

void QueryBuffer::rebuild(const uint64_t num_bytes) {
  // this used to just call BufferWrapper::rebuild
  // but surely that would not have worked anyway?
  auto const buffer_type = getBufferWrapper()->getType();
  destroy();
  create(buffer_type, num_bytes);
}

const gfx::BufferWrapper* QueryBuffer::getBufferWrapper() const {
  if (buffers_and_descriptor_.imported_buffer) {
    return buffers_and_descriptor_.imported_buffer.get();
  } else {
    return &buffers_and_descriptor_.host_visible_buffer->getSourceBufferWrapper();
  }
}

gfx::BufferWrapper* QueryBuffer::getBufferWrapper() {
  if (buffers_and_descriptor_.imported_buffer) {
    return buffers_and_descriptor_.imported_buffer.get();
  } else {
    return &buffers_and_descriptor_.host_visible_buffer->getSourceBufferWrapper();
  }
}

//
// QueryLayoutBuffer
//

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

BufferMemoryDescriptor QueryLayoutBuffer::getBufferMemoryDescriptor() {
  return src_interop_buffer_.getBufferMemoryDescriptor();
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

//
// QueryVertexBuffer
//

QueryVertexBuffer::QueryVertexBuffer(gfx::ImportedBufferManager& imported_buffer_mgr,
                                     const uint64_t num_bytes)
    : QueryLayoutBuffer(
          imported_buffer_mgr,
          num_bytes,
          QueryLayoutBuffer::BufferTypeValidator<gfx::BufferType::kVertexBuffer>()) {}

QueryVertexBuffer::QueryVertexBuffer(gfx::ImportedBufferManager& imported_buffer_mgr,
                                     void* data,
                                     const uint64_t num_bytes,
                                     const gfx::BufferLayoutShPtr& layout_ptr)
    : QueryLayoutBuffer(
          imported_buffer_mgr,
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

//
// QueryIndexBuffer
//

QueryIndexBuffer::QueryIndexBuffer(gfx::ImportedBufferManager& imported_buffer_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(imported_buffer_mgr, gfx::BufferType::kIndexBuffer, 0) {
  auto* source_buffer = getBufferWrapper();
  CHECK_EQ(source_buffer->getType(), gfx::BufferType::kIndexBuffer);
  auto& index_buffer = static_cast<gfx::IndexBuffer&>(*source_buffer);
  index_buffer.create(nullptr, num_bytes);
}

QueryIndexBuffer::QueryIndexBuffer(gfx::ImportedBufferManager& imported_buffer_mgr,
                                   const std::vector<uint32_t>& items)
    : QueryBuffer(imported_buffer_mgr, gfx::BufferType::kIndexBuffer, 0) {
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

//
// QueryShaderStorageBuffer
//

QueryShaderStorageBuffer::QueryShaderStorageBuffer(
    gfx::ImportedBufferManager& imported_buffer_mgr,
    const uint64_t num_bytes)
    : QueryLayoutBuffer(imported_buffer_mgr,
                        num_bytes,
                        QueryLayoutBuffer::BufferTypeValidator<
                            gfx::BufferType::kShaderStorageBuffer>()) {}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(
    gfx::ImportedBufferManager& imported_buffer_mgr,
    void* data,
    const uint64_t num_bytes,
    const gfx::BufferLayoutShPtr& layout_ptr)
    : QueryLayoutBuffer(imported_buffer_mgr,
                        data,
                        num_bytes,
                        layout_ptr,
                        QueryLayoutBuffer::BufferTypeValidator<
                            gfx::BufferType::kShaderStorageBuffer>()) {}

gfx::ShaderStorageBuffer* QueryShaderStorageBuffer::unmapForDraw() {
  unmap();
  return static_cast<gfx::ShaderStorageBuffer*>(src_interop_buffer_.getBufferWrapper());
}

//
// QueryIndirectVbo
//

QueryIndirectVbo::QueryIndirectVbo(gfx::ImportedBufferManager& imported_buffer_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(imported_buffer_mgr,
                  gfx::BufferType::kIndirectDrawVertexBuffer,
                  num_bytes) {}

QueryIndirectVbo::QueryIndirectVbo(gfx::ImportedBufferManager& imported_buffer_mgr,
                                   const std::vector<gfx::IndirectDrawVertexData>& items)
    : QueryBuffer(imported_buffer_mgr, gfx::BufferType::kIndirectDrawVertexBuffer, 0) {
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

//
// QueryIndirectIbo
//

QueryIndirectIbo::QueryIndirectIbo(gfx::ImportedBufferManager& imported_buffer_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(imported_buffer_mgr,
                  gfx::BufferType::kIndirectDrawIndexBuffer,
                  num_bytes) {}

QueryIndirectIbo::QueryIndirectIbo(gfx::ImportedBufferManager& imported_buffer_mgr,
                                   const std::vector<gfx::IndirectDrawIndexData>& items)
    : QueryBuffer(imported_buffer_mgr, gfx::BufferType::kIndirectDrawIndexBuffer, 0) {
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
