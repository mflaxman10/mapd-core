#include "QueryRenderer/Interop/QueryBuffer.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLBaseBuffer.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "Shared/scope.h"

#ifdef HAVE_CUDA
#include "QueryRenderer/Utils/CudaUtils.h"

// don't reorder - need to include cuda.h, set gl namespace if necessary, then include
// cudaGL.h NOTE: the cuda.h include should be done in the header.
#if CUDA_VERSION < 10010
using namespace gl;  // note, we need to do this before importing from cudaGL.h
#endif               // CUDA_VERSION < 10010
#include <cudaGL.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

namespace {
constexpr gfx::BufferAccessType default_access_type = gfx::BufferAccessType::kDeviceLocal;
constexpr gfx::BufferAccessFreq default_access_freq = gfx::BufferAccessFreq::kDynamic;
}  // namespace

QueryBuffer::QueryBuffer(gfx::ResourceManager& resource_mgr,
                         const gfx::BufferType buffer_type,
                         const uint64_t num_bytes)
    // clang-format off
    : resource_mgr_{resource_mgr}
    , buffer_resource_{nullptr}
    , mapped_used_byte_size_{0}
#ifdef HAVE_CUDA
    , cuda_resource_ctx_{nullptr}
    , cuda_gfx_resource_{nullptr}
#endif  // HAVE_CUDA
// clang-format on
{
  if (num_bytes > 0) {
    buffer_resource_ =
        resource_mgr_.createBuffer(buffer_type,
                                   "QueryBuffer (" + to_string(buffer_type) + ")",
                                   num_bytes,
                                   default_access_type,
                                   default_access_freq);
  } else {
    buffer_resource_ =
        resource_mgr_.createBuffer(buffer_type,
                                   "QueryBuffer (" + to_string(buffer_type) + ")",
                                   default_access_type,
                                   default_access_freq);
  }
}

QueryBuffer::~QueryBuffer() {
#ifdef HAVE_CUDA
  if (cuda_gfx_resource_) {
    auto gpu_id = getGpuId();
    CUcontext current_cuda_context;
    CUresult result = cuCtxGetCurrent(&current_cuda_context);

    if (result != CUDA_ERROR_DEINITIALIZED && result != CUDA_ERROR_NOT_INITIALIZED) {
      // verify that cuda's not being shut down.
      // This destructor may have been triggered
      // by a program exit, therefore cuda could
      // be in shutdown mode before we get here.

      CHECK_RENDER_CUDA_ERRORS(result, gpu_id);
      CHECK(cuda_resource_ctx_);
      CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cuda_resource_ctx_), gpu_id);
      ScopeGuard reset_cuda_context = [&current_cuda_context, gpu_id] {
        CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(current_cuda_context), gpu_id);
      };

      // make sure the resource is unmapped before unregistering
      releaseHandleForRenderUse();
      removeCudaGraphicsResource();
    }
  }
#endif
  if (buffer_resource_) {
    resource_mgr_.destroyBuffer(std::move(buffer_resource_));
  }
}

int32_t QueryBuffer::getGpuId() const {
  CHECK(buffer_resource_ != nullptr);
  return buffer_resource_->getDeviceContext().getGpuId();
}

namespace {
constexpr uint64_t max_buffer_size() {
  return 0x1660000000;  // max buf size of 96GB (max gpu mem using NVLink with a )
}

constexpr uint64_t max_4byte_int() {
  return 0xFFFFFFFF;
}

#ifdef HAVE_CUDA

//
// validates that the currently active cuda context matches a device id.
// returns current active context
//
CUcontext validate_active_cuda_context(GpuId gpu_id) {
  CUcontext cuda_context;
  CUdevice cuda_context_device;

  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&cuda_context), gpu_id);
  CHECK(cuda_context);

  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&cuda_context_device), gpu_id);
  RUNTIME_EX_ASSERT(cuda_context_device == static_cast<int>(gpu_id),
                    "Invalid cuda context. Device " +
                        std::to_string(cuda_context_device) +
                        " for cuda context does not match the InteropBuffer device " +
                        std::to_string(gpu_id));

  return cuda_context;
}

//
// validates that the currently active cuda context matches a device id/cuda_context.
//
void validate_active_cuda_context(GpuId gpu_id, CUcontext in_cuda_context) {
  auto current_cuda_context = validate_active_cuda_context(gpu_id);
  RUNTIME_EX_ASSERT(
      current_cuda_context == in_cuda_context,
      "Invalid cuda context. Initial cuda context used for creating a graphics "
      "resource " +
          std::to_string(reinterpret_cast<std::uintptr_t>(in_cuda_context)) +
          " does not match the currently active context " +
          std::to_string(reinterpret_cast<std::uintptr_t>(current_cuda_context)));
}
#endif  // HAVE_CUDA

}  // namespace

InteropBufferHandle QueryBuffer::getHandleForInteropUse(
    const bool use_all_allocated_bytes) {
  if (mapped_buffer_handle_.handle) {
    return mapped_buffer_handle_;
  }
  CHECK(buffer_resource_);

  const auto gpu_id = getGpuId();
  auto& mapped_byte_size = mapped_buffer_handle_.num_bytes;
  auto num_buffer_bytes = buffer_resource_->getNumBytes();

#ifdef HAVE_CUDA
  // now map the buffer for cuda
  initCudaGraphicsResource();
  CHECK(cuda_gfx_resource_);

  CUresult result = cuGraphicsMapResources(1, &cuda_gfx_resource_, 0);
  if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
    throw gfx::OutOfGpuMemoryError(
        "Cuda error code=" + std::to_string(result) +
        ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED mapping buffer to cuda, "
        "possibly not enough gpu memory available for the requested buffer size of " +
        std::to_string(buffer_resource_->getNumBytes()) + " bytes.");
  }
  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
      result, gpu_id, "mapping query buffer " + std::string(*this));

  // NOTE: so it seems that although the second argument to
  // cuGraphicsResourceGetMappedPointer() is a size_t*, from experimentation its seems
  // the nvidia driver only works on a 32-bit unsigned value. What's also odd, from
  // experimentation, that if you map a buffer with a size > uint32_t limit (i.e.
  // 4294967296), the returned value of the size_t* argument is the difference between
  // max(uint32_t) and value. So there is odd logic below in an attempt to get the
  // appopriate mapped byte size into a 64-bit value. This was observed with empirical
  // evidence on 410.66 drivers on ubuntu 18.04 (10/18/2018).
  // The logic below is an attempt to be safe in case the driver were to change in the
  // future and work appropriately on 64-bit size_t
  RUNTIME_EX_ASSERT(num_buffer_bytes <= max_buffer_size(),
                    "Only buffers less than size " + std::to_string(max_buffer_size()) +
                        " are supported.");

  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
      cuGraphicsResourceGetMappedPointer(
          reinterpret_cast<CUdeviceptr*>(&mapped_buffer_handle_.handle),
          reinterpret_cast<size_t*>(&mapped_byte_size),
          cuda_gfx_resource_),
      gpu_id,
      "mapping cuda buffer " + std::string(*this));

  if (num_buffer_bytes == (mapped_byte_size & max_4byte_int())) {
    mapped_byte_size = num_buffer_bytes;
  } else if (num_buffer_bytes > max_4byte_int()) {
    for (uint64_t i = 1; i <= (max_buffer_size() >> 32); ++i) {
      // going bit-by-bit to capture the real mapped buffer size due to the NOTE above.
      // With a 96GB max buffer size, this loop will iterate a max 22 times
      // (0x166FFFFFFF >> 32)
      if (num_buffer_bytes == (i << 32) + (mapped_byte_size & max_4byte_int())) {
        mapped_byte_size = num_buffer_bytes;
        break;
      }
    }
  }
#else
  THROW_RUNTIME_EX("Cuda-disabled interop is currently unsupported");
#endif  // HAVE_CUDA

  if (use_all_allocated_bytes) {
    LOG_IF(ERROR, mapped_byte_size != num_buffer_bytes)
        << "QueryBuffer " << gpu_id << ": couldn't successfully map all "
        << num_buffer_bytes << " bytes. Was only able to map " << mapped_byte_size
        << " bytes for cuda.";

  } else {
    LOG_IF(WARNING, mapped_byte_size != num_buffer_bytes)
        << "QueryBuffer " << gpu_id << ": couldn't successfully map all "
        << num_buffer_bytes << " bytes. Was only able to map " << mapped_byte_size
        << " bytes for cuda.";
  }

  return mapped_buffer_handle_;
}

void QueryBuffer::releaseHandleForRenderUse() {
  if (mapped_buffer_handle_.handle == nullptr) {
    return;
  }

#ifdef HAVE_CUDA
  // unmap buffer object
  CHECK(cuda_gfx_resource_);
  CHECK(mapped_buffer_handle_.handle);
  auto gpu_id = getGpuId();
  validate_active_cuda_context(gpu_id, cuda_resource_ctx_);
  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
      cuGraphicsUnmapResources(1, (CUgraphicsResource*)&cuda_gfx_resource_, 0),
      gpu_id,
      "unmapping query buffer " + std::string(*this));
#else
  THROW_RUNTIME_EX("Cuda-disabled interop currently unsupported.");
#endif  // HAVE_CUDA
  mapped_buffer_handle_ = {nullptr, 0};
}

void QueryBuffer::updateMappedBytesUsedPostQuery(const uint64_t num_used_bytes) {
  mapped_used_byte_size_ = num_used_bytes;
  releaseHandleForRenderUse();
}

gfx::ResourceType QueryBuffer::getResourceType() const {
  CHECK(buffer_resource_);
  return buffer_resource_->getResourceType();
}

uint64_t QueryBuffer::getNumUsedBytes(const QueryDataLayoutShPtr& layout_ptr) const {
  RUNTIME_EX_ASSERT(!layout_ptr,
                    "getNumUsedBytes() must take no arguments. Perhaps this function "
                    "was meant to be overridden by a derived class");
  return mapped_used_byte_size_;
}

uint64_t QueryBuffer::getNumBytes() const {
  return (buffer_resource_ ? buffer_resource_->getNumBytes() : 0);
}

void QueryBuffer::setUsedBytes(const uint64_t mapped_used_bytes) {
  mapped_used_byte_size_ = mapped_used_bytes;
}

void QueryBuffer::rebuild(const uint64_t num_bytes) {
  RUNTIME_EX_ASSERT(mapped_buffer_handle_.handle == nullptr,
                    "Cannot rebuild a buffer while it is currently mapped for interop.");

  if (buffer_resource_) {
    if (num_bytes != buffer_resource_->getNumBytes()) {
#ifdef HAVE_CUDA
      removeCudaGraphicsResource();
#endif  // HAVE_CUDA

      buffer_resource_->rebuild(nullptr, num_bytes);

#ifdef HAVE_CUDA
      initCudaGraphicsResource();
#endif  // HAVE_CUDA
    }

    reset();
  }
}

void QueryBuffer::reset() {
  mapped_used_byte_size_ = 0;
}

const gfx::BufferWrapper* QueryBuffer::getBufferWrapper() const {
  CHECK(buffer_resource_);
  return buffer_resource_.get();
}

gfx::BufferWrapper* QueryBuffer::getBufferWrapper() {
  CHECK(buffer_resource_);
  return buffer_resource_.get();
}

QueryBuffer::operator std::string() const {
  return "QueryBuffer(num bytes: " + std::to_string(getNumBytes()) +
         ", num used bytes: " + std::to_string(getNumUsedBytes()) +
         ", resource : " + gfx::to_string(buffer_resource_->getResourceType()) + ")";
}

#ifdef HAVE_CUDA
void QueryBuffer::initCudaGraphicsResource() {
  if (!cuda_gfx_resource_) {
    CHECK(cuda_resource_ctx_ == nullptr);

    auto gpu_id = getGpuId();
    auto active_cuda_context = validate_active_cuda_context(gpu_id);
    CHECK(active_cuda_context != nullptr);
    auto resource_handle = static_cast<GLuint>(buffer_resource_->getResourceHandle());
    CHECK_NE(resource_handle, GLuint(0));

    CUresult result = cuGraphicsGLRegisterBuffer(
        &cuda_gfx_resource_, resource_handle, CU_GRAPHICS_REGISTER_FLAGS_NONE);

    if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
      throw gfx::OutOfGpuMemoryError(
          "Cuda error code=" + std::to_string(result) +
          ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED, possibly not enough gpu "
          "memory available for the requested buffer size of " +
          std::to_string(buffer_resource_->getNumBytes()) + " bytes on gpu " +
          std::to_string(gpu_id) + ".");
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(result,
                                      gpu_id,
                                      "registering interop buffer of type " +
                                          gfx::to_string(buffer_resource_->getType()));

    cuda_resource_ctx_ = active_cuda_context;
  }
}

void QueryBuffer::removeCudaGraphicsResource() {
  if (cuda_gfx_resource_) {
    CHECK(cuda_resource_ctx_ != nullptr);
    CHECK(buffer_resource_);

    auto gpu_id = getGpuId();
    validate_active_cuda_context(gpu_id, cuda_resource_ctx_);

    GLuint resource_handle = buffer_resource_->getResourceHandle();
    CHECK(resource_handle);

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(cuGraphicsUnregisterResource(cuda_gfx_resource_),
                                      gpu_id,
                                      "unregistering query buffer " + std::string(*this));
    cuda_gfx_resource_ = nullptr;
    cuda_resource_ctx_ = nullptr;
  }
}

#endif  // HAVE_CUDA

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

InteropBufferHandle QueryLayoutBuffer::getHandleForInteropUse(
    const bool use_all_allocated_bytes) {
  return src_interop_buffer_.getHandleForInteropUse(use_all_allocated_bytes);
}

void QueryLayoutBuffer::releaseHandleForRenderUse() {
  return src_interop_buffer_.releaseHandleForRenderUse();
}

void QueryLayoutBuffer::updateMappedBytesUsedPostQuery(const uint64_t num_used_bytes) {
  src_interop_buffer_.updateMappedBytesUsedPostQuery(num_used_bytes);
}

void QueryLayoutBuffer::rebuild(const uint64_t num_bytes) {
  src_interop_buffer_.rebuild(num_bytes);
}

void QueryLayoutBuffer::reset() {
  src_interop_buffer_.reset();
  deleteAllQueryDataLayouts();
}

gfx::ResourceType QueryLayoutBuffer::getResourceType() const {
  return src_interop_buffer_.getResourceType();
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

  getLayoutManager().replaceBufferLayoutAtOffset(
      gfx_compatible_layout, used_bytes, offset_bytes);
  query_data_layout_ptr_ = query_data_layout_ptr;
}

void QueryLayoutBuffer::deleteAllQueryDataLayouts() {
  query_data_layout_ptr_ = nullptr;
  getLayoutManager().deleteAllBufferLayouts();
}

gfx::BufferLayoutManager& QueryLayoutBuffer::getLayoutManager() const {
  return static_cast<const gfx::LayoutBuffer*>(src_interop_buffer_.getBufferWrapper())
      ->getLayoutManager();
}

QueryVertexBuffer::QueryVertexBuffer(gfx::ResourceManager& resource_mgr,
                                     const uint64_t num_bytes)
    : QueryLayoutBuffer(
          resource_mgr,
          num_bytes,
          QueryLayoutBuffer::BufferTypeValidator<gfx::BufferType::kVertexBuffer>()) {}

QueryVertexBuffer::QueryVertexBuffer(gfx::ResourceManager& resource_mgr,
                                     void* data,
                                     const uint64_t num_bytes,
                                     const gfx::BufferLayoutShPtr& layout_ptr)
    : QueryLayoutBuffer(
          resource_mgr,
          data,
          num_bytes,
          layout_ptr,
          QueryLayoutBuffer::BufferTypeValidator<gfx::BufferType::kVertexBuffer>()) {}

const gfx::VertexBuffer* QueryVertexBuffer::getVertexBufferPtr() const {
  return static_cast<const gfx::VertexBuffer*>(src_interop_buffer_.getBufferWrapper());
}

uint32_t QueryVertexBuffer::numVertices(const QueryDataLayoutShPtr& layout_ptr) const {
  auto* buffer_resource = getVertexBufferPtr();
  CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
  return (buffer_resource ? buffer_resource->getLayoutManager().numItems(
                                layout_ptr ? layout_ptr->getBufferLayout() : nullptr)
                          : 0);
}

void QueryVertexBuffer::updateSubDataWithLayout(const void* data,
                                                const uint64_t num_bytes,
                                                const uint64_t offset_bytes,
                                                const gfx::BufferLayoutShPtr& layout) {
  auto* vbo = static_cast<gfx::VertexBuffer*>(src_interop_buffer_.getBufferWrapper());
  vbo->updateSubDataWithLayout(data, num_bytes, offset_bytes, layout);
}

QueryIndexBuffer::QueryIndexBuffer(gfx::ResourceManager& resource_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(resource_mgr, gfx::BufferType::kIndexBuffer, num_bytes) {}

QueryIndexBuffer::QueryIndexBuffer(gfx::ResourceManager& resource_mgr,
                                   const std::vector<uint32_t>& items)
    : QueryBuffer(resource_mgr, gfx::BufferType::kIndexBuffer, 0) {
  CHECK(buffer_resource_);
  CHECK_EQ(buffer_resource_->getType(), gfx::BufferType::kIndexBuffer);
  auto* index_buffer = static_cast<gfx::IndexBuffer*>(buffer_resource_.get());
  index_buffer->create(items);
}

const gfx::IndexBuffer* QueryIndexBuffer::getIndexBufferPtr() const {
  CHECK(buffer_resource_);
  return static_cast<gfx::IndexBuffer*>(buffer_resource_.get());
}

uint32_t QueryIndexBuffer::numItems() const {
  auto* buffer_resource = getIndexBufferPtr();
  return (buffer_resource ? buffer_resource->numItems() : 0);
}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(gfx::ResourceManager& resource_mgr,
                                                   const uint64_t num_bytes)
    : QueryLayoutBuffer(resource_mgr,
                        num_bytes,
                        QueryLayoutBuffer::BufferTypeValidator<
                            gfx::BufferType::kShaderStorageBuffer>()) {}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(
    gfx::ResourceManager& resource_mgr,
    void* data,
    const uint64_t num_bytes,
    const gfx::BufferLayoutShPtr& layout_ptr)
    : QueryLayoutBuffer(resource_mgr,
                        data,
                        num_bytes,
                        layout_ptr,
                        QueryLayoutBuffer::BufferTypeValidator<
                            gfx::BufferType::kShaderStorageBuffer>()) {}

const gfx::ShaderStorageBuffer* QueryShaderStorageBuffer::getShaderStorageBufferPtr()
    const {
  return static_cast<const gfx::ShaderStorageBuffer*>(
      src_interop_buffer_.getBufferWrapper());
}

QueryIndirectVbo::QueryIndirectVbo(gfx::ResourceManager& resource_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(resource_mgr, gfx::BufferType::kIndirectDrawVertexBuffer, num_bytes) {}

QueryIndirectVbo::QueryIndirectVbo(gfx::ResourceManager& resource_mgr,
                                   const std::vector<gfx::IndirectDrawVertexData>& items)
    : QueryBuffer(resource_mgr, gfx::BufferType::kIndirectDrawVertexBuffer, 0) {
  CHECK(buffer_resource_);
  CHECK_EQ(buffer_resource_->getType(), gfx::BufferType::kIndirectDrawVertexBuffer);
  auto* indirect_vbo =
      static_cast<gfx::IndirectDrawVertexBuffer*>(buffer_resource_.get());
  indirect_vbo->create(items);
}

const gfx::IndirectDrawVertexBuffer* QueryIndirectVbo::getIndirectVboPtr() const {
  CHECK(buffer_resource_);
  return dynamic_cast<gfx::IndirectDrawVertexBuffer*>(buffer_resource_.get());
}

uint32_t QueryIndirectVbo::numItems() const {
  auto* buffer_resource = getIndirectVboPtr();
  return (buffer_resource ? buffer_resource->numItems() : 0);
}

QueryIndirectIbo::QueryIndirectIbo(gfx::ResourceManager& resource_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(resource_mgr, gfx::BufferType::kIndirectDrawIndexBuffer, num_bytes) {}

QueryIndirectIbo::QueryIndirectIbo(gfx::ResourceManager& resource_mgr,
                                   const std::vector<gfx::IndirectDrawIndexData>& items)
    : QueryBuffer(resource_mgr, gfx::BufferType::kIndirectDrawIndexBuffer, 0) {
  CHECK(buffer_resource_);
  CHECK_EQ(buffer_resource_->getType(), gfx::BufferType::kIndirectDrawIndexBuffer);
  auto* indirect_ibo = static_cast<gfx::IndirectDrawIndexBuffer*>(buffer_resource_.get());
  indirect_ibo->create(items);
}

const gfx::IndirectDrawIndexBuffer* QueryIndirectIbo::getIndirectIboPtr() const {
  CHECK(buffer_resource_);
  return static_cast<const gfx::IndirectDrawIndexBuffer*>(buffer_resource_.get());
}

uint32_t QueryIndirectIbo::numItems() const {
  auto* buffer_resource = getIndirectIboPtr();
  return (buffer_resource ? buffer_resource->numItems() : 0);
}

}  // namespace QueryRenderer
