#include "QueryBuffer.h"
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Drivers/GL/Resources/GLBaseBuffer.h>
#include <GfxDriver/Resources/ResourceManager.h>

#ifdef HAVE_CUDA
#include "../Utils/CudaUtils.h"
// don't reorder
#include <cuda.h>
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
    : resource_mgr_(resource_mgr)
    , buffer_resource_(nullptr)
    , is_mapped_for_interop_(false)
    , used_bytes_(0)
#ifdef HAVE_CUDA
    , mapped_interop_ptr_(0)
    , mapped_used_bytes_(0)
#endif  // HAVE_CUDA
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

#ifdef HAVE_CUDA
  initCudaGraphicsResource();
#endif
}

QueryBuffer::~QueryBuffer() {
#ifdef HAVE_CUDA
  removeAllCudaGraphicsResources();
#endif
  if (buffer_resource_) {
    resource_mgr_.destroyBuffer(std::move(buffer_resource_));
  }
}

int32_t QueryBuffer::getGpuId() const {
  CHECK(buffer_resource_ != nullptr);
  return buffer_resource_->getDeviceContext().getGpuId();
}

std::string QueryBuffer::printInfo() const {
  return "num bytes: " + std::to_string(getNumBytes()) +
         ", num used bytes: " + std::to_string(getNumUsedBytes()) + ", resource id: " +
         (buffer_resource_ ? std::to_string(buffer_resource_->getResourceHandle())
                           : "undefined");
}

#ifdef HAVE_CUDA
namespace {
constexpr uint64_t max_buffer_size() {
  return 0x1660000000;  // max buf size of 96GB (max gpu mem using NVLink)
}

constexpr uint64_t max_4byte_int() {
  return 0xFFFFFFFF;
}
}  // namespace

CudaHandle QueryBuffer::getCudaHandleForCudaUse(const bool use_all_allocated_bytes) {
  const auto gpu_id = getGpuId();

  // TODO(croot): what if the buffer is already being used in some operation.
  // We may want to look into some kind of command queue on the buffers,
  // using some kind of sync object or the like
  bool mapped = false;
  if (!is_mapped_for_interop_) {
    // now map the buffer for cuda
    CUgraphicsResource cuda_gfx_resource = getCudaGraphicsResource();
    mapCudaGraphicsResource(cuda_gfx_resource);

    CHECK(buffer_resource_);
    auto num_buffer_bytes = buffer_resource_->getNumBytes();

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
    uint64_t mapped_bytes = 0;
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsResourceGetMappedPointer(&mapped_interop_ptr_,
                                           reinterpret_cast<size_t*>(&mapped_bytes),
                                           cuda_gfx_resource),
        gpu_id,
        "mapping cuda buffer " + std::string(*this));

    mapped_used_bytes_ = mapped_bytes;
    if (num_buffer_bytes == mapped_bytes ||
        num_buffer_bytes == (mapped_bytes & max_4byte_int())) {
      mapped_used_bytes_ = num_buffer_bytes;
    } else if (num_buffer_bytes > max_4byte_int()) {
      for (uint64_t i = 1; i <= (max_buffer_size() >> 32); ++i) {
        // only going 0x8FFFFFFFF deep here, so max of 38.5GB buffer
        // TODO(croot): should we go higher than this?
        if (num_buffer_bytes == (i << 32) + (mapped_bytes & max_4byte_int())) {
          mapped_used_bytes_ = num_buffer_bytes;
          break;
        }
      }
    }

    if (use_all_allocated_bytes) {
      LOG_IF(ERROR, mapped_used_bytes_ != num_buffer_bytes)
          << "QueryBuffer " << gpu_id << ": couldn't successfully map all "
          << num_buffer_bytes << " bytes. Was only able to map " << mapped_used_bytes_
          << " bytes for cuda.";

    } else {
      LOG_IF(WARNING, mapped_used_bytes_ != num_buffer_bytes)
          << "QueryBuffer " << gpu_id << ": couldn't successfully map all "
          << num_buffer_bytes << " bytes. Was only able to map " << mapped_used_bytes_
          << " bytes for cuda.";
    }

    is_mapped_for_interop_ = true;
    mapped = true;
  }

  return CudaHandle(
      reinterpret_cast<void*>(mapped_interop_ptr_), mapped_used_bytes_, mapped);
}

void QueryBuffer::unsetCudaHandleForRenderUse() {
  if (!is_mapped_for_interop_) {
    return;
  }

  // unmap buffer object
  CUgraphicsResource cuda_gfx_resource = getCudaGraphicsResource();
  unmapCudaGraphicsResource(cuda_gfx_resource);

  is_mapped_for_interop_ = false;
  mapped_interop_ptr_ = 0;
  mapped_used_bytes_ = 0;
}

CudaHandle QueryBuffer::getCudaHandlePreQuery(const bool use_all_allocated_bytes) {
  // Handling the state of the buffer since the GL VBO needs to be mapped/unmapped to/from
  // a CUDA buffer. Managing the state ensures that the mapping/unmapping is done in the
  // appropriate order.

  // TODO(croot): make thread safe? There is already a mutex in the QueryRenderManager
  // class so it is essentially thread safe now, but perhaps that mutex should be here, or
  // an additional one here. Might improve thread performance.
  return getCudaHandleForCudaUse(use_all_allocated_bytes);
}
#endif  // HAVE_CUDA

void QueryBuffer::updatePostQuery(const uint64_t num_used_bytes) {
  used_bytes_ = num_used_bytes;

#ifdef HAVE_CUDA
  unsetCudaHandleForRenderUse();
#endif
}

void QueryBuffer::rebuild(const uint64_t num_bytes) {
  RUNTIME_EX_ASSERT(!is_mapped_for_interop_,
                    "Cannot rebuild a buffer while it is currently mapped for cuda.");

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

QueryBuffer::operator std::string() const {
  return "QueryBuffer(" + printInfo() + ")";
}

#ifdef HAVE_CUDA
void QueryBuffer::initCudaGraphicsResource() {
  CUcontext current_cuda_context;
  CUdevice cuda_context_device;

  CHECK(!is_mapped_for_interop_);

  auto gpu_id = getGpuId();
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&current_cuda_context), gpu_id);
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&cuda_context_device), gpu_id);

  RUNTIME_EX_ASSERT(cuda_context_device == static_cast<int>(gpu_id),
                    "QueryBuffer " + std::to_string(gpu_id) +
                        ": Invalid cuda context for QueryBuffer. Device " +
                        std::to_string(cuda_context_device) +
                        " for cuda context does not match the QueryBuffer device " +
                        std::to_string(gpu_id));

  CHECK(current_cuda_context != nullptr);
  CHECK(buffer_resource_);
  GLuint resource_handle = buffer_resource_->getResourceHandle();
  CHECK(resource_handle);

  const auto itr = cuda_resource_map_.find(current_cuda_context);
  if (itr == cuda_resource_map_.end()) {
    CUgraphicsResource cuda_gfx_resource;
    CUresult result = cuGraphicsGLRegisterBuffer(
        &cuda_gfx_resource, resource_handle, CU_GRAPHICS_REGISTER_FLAGS_NONE);

    if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
      throw gfx::OutOfGpuMemoryError(
          "Cuda error code=" + std::to_string(result) +
          ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED, possibly not enough gpu "
          "memory available for the requested buffer size of " +
          std::to_string(buffer_resource_->getNumBytes()) + " bytes.");
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        result, gpu_id, "registering query buffer " + std::string(*this));
    cuda_resource_map_.insert(std::make_pair(current_cuda_context, cuda_gfx_resource));
  }
}

void QueryBuffer::removeCudaGraphicsResource() {
  CUcontext current_cuda_context;
  CUdevice cuda_context_device;

  CHECK(!is_mapped_for_interop_);

  auto gpu_id = getGpuId();
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&current_cuda_context), gpu_id);
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&cuda_context_device), gpu_id);

  RUNTIME_EX_ASSERT(cuda_context_device == static_cast<int>(gpu_id),
                    "QueryBuffer " + std::to_string(gpu_id) +
                        ": Invalid cuda context for QueryBuffer. Device " +
                        std::to_string(cuda_context_device) +
                        " for cuda context does not match the QueryBuffer device " +
                        std::to_string(gpu_id));

  CHECK(current_cuda_context != nullptr);
  CHECK(buffer_resource_);
  GLuint resource_handle = buffer_resource_->getResourceHandle();
  CHECK(resource_handle);

  const auto itr = cuda_resource_map_.find(current_cuda_context);
  if (itr != cuda_resource_map_.end()) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(cuGraphicsUnregisterResource(itr->second),
                                      gpu_id,
                                      "unregistering query buffer " + std::string(*this));

    cuda_resource_map_.erase(itr);
  }
}

void QueryBuffer::removeAllCudaGraphicsResources() {
  // NOTE:   there can only be one registered graphics resource per context
  // see: https://docs.nvidia.com/cuda/cuda-c-programming-guide/#graphics-interoperability
  // as it states in that document:
  // "Each CUDA context which intends to use the resource is required to register it
  // separately." So, we are maintaining registered resources via an unordered_map by
  // context.
  // TODO(croot): should we let the caller be responsible for registering the resource
  // instead and pass it as an argument?

  // return to the previous cuda context after
  // unregistering all remaining resources
  // for each context
  if (cuda_resource_map_.size()) {
    auto gpu_id = getGpuId();
    if (buffer_resource_) {
      if (buffer_resource_->isUsable()) {
        CUcontext current_cuda_context;
        CUresult result = cuCtxGetCurrent(&current_cuda_context);

        if (result != CUDA_ERROR_DEINITIALIZED && result != CUDA_ERROR_NOT_INITIALIZED) {
          // verify that cuda's not being shut down.
          // This destructor may have been triggered
          // by a program exit, therefore cuda could
          // be in shutdown mode before we get here.

          CHECK_RENDER_CUDA_ERRORS(result, gpu_id);
          for (const auto& item : cuda_resource_map_) {
            CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(item.first), gpu_id);

            // make sure the resource is unmapped before unregistering
            unmapCudaGraphicsResource(item.second);

            CHECK_RENDER_CUDA_ERRORS(cuGraphicsUnregisterResource(item.second), gpu_id);
          }
          CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(current_cuda_context), gpu_id);
        }
      } else {
        LOG(WARNING) << "QueryBuffer has a device resource of type: "
                     << buffer_resource_->getResourceType()
                     << " that is partially destroyed (unusable). There are "
                     << cuda_resource_map_.size()
                     << " cuda resources possibly left dangling on gpu " << gpu_id << ".";
      }
    }
  }
  cuda_resource_map_.clear();
}

CUgraphicsResource QueryBuffer::getCudaGraphicsResource() {
  CUcontext current_cuda_context;
  CUdevice cuda_context_device;

  auto gpu_id = getGpuId();
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&current_cuda_context), gpu_id);
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&cuda_context_device), gpu_id);

  RUNTIME_EX_ASSERT(cuda_context_device == static_cast<int>(gpu_id),
                    "QueryBuffer " + std::to_string(gpu_id) +
                        ": Invalid cuda context for QueryBuffer. Device " +
                        std::to_string(cuda_context_device) +
                        " for cuda context does not match the QueryBuffer device " +
                        std::to_string(gpu_id));

  CHECK(current_cuda_context != nullptr);
  CHECK(buffer_resource_);
  GLuint resource_handle = buffer_resource_->getResourceHandle();
  CHECK(resource_handle);

  auto itr = cuda_resource_map_.find(current_cuda_context);
  if (itr == cuda_resource_map_.end()) {
    initCudaGraphicsResource();
    itr = cuda_resource_map_.find(current_cuda_context);
    CHECK(itr != cuda_resource_map_.end());
  }
  return itr->second;
}

void QueryBuffer::mapCudaGraphicsResource(CUgraphicsResource& cuda_gfx_resource) {
  if (mapped_cuda_resources_.find(cuda_gfx_resource) == mapped_cuda_resources_.end()) {
    CUresult result = cuGraphicsMapResources(1, &cuda_gfx_resource, 0);

    if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
      throw gfx::OutOfGpuMemoryError(
          "Cuda error code=" + std::to_string(result) +
          ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED mapping buffer to cuda, "
          "possibly not enough gpu "
          "memory available for the requested buffer size of " +
          std::to_string(buffer_resource_->getNumBytes()) + " bytes.");
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        result, getGpuId(), "mapping query buffer " + std::string(*this));

    mapped_cuda_resources_.insert(cuda_gfx_resource);
  }  // already mapped otherwise
}

void QueryBuffer::unmapCudaGraphicsResource(const CUgraphicsResource& cuda_gfx_resource) {
  const auto itr = mapped_cuda_resources_.find(cuda_gfx_resource);
  if (itr != mapped_cuda_resources_.end()) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, (CUgraphicsResource*)&cuda_gfx_resource, 0),
        getGpuId(),
        "unmapping query buffer " + std::string(*this));
    mapped_cuda_resources_.erase(itr);
  }
  // TODO(croot): throw an error if nothing to unmap?
}

#endif  // HAVE_CUDA

uint64_t QueryLayoutBuffer::getNumUsedBytes(
    const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(buffer_resource_ && (!layout_ptr || layout_ptr->hasBeenConverted()));
  return getGLResource()->getLayoutManager().getNumUsedBytes(
      layout_ptr ? layout_ptr->getBufferLayout() : nullptr);
}

uint64_t QueryLayoutBuffer::getLayoutOffsetBytes(
    const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(buffer_resource_ && layout_ptr && layout_ptr->hasBeenConverted());
  return getGLResource()
      ->getLayoutManager()
      .getBufferLayoutData(layout_ptr->getBufferLayout())
      .second;
}

void QueryLayoutBuffer::reset() {
  QueryBuffer::reset();
  deleteAllQueryDataLayouts();
}

bool QueryLayoutBuffer::hasAttribute(const std::string& attr_name,
                                     const QueryDataLayout* layout_ptr) const {
  CHECK(buffer_resource_ && (!layout_ptr || layout_ptr->hasBeenConverted()));
  return getGLResource()->getLayoutManager().hasAttribute(
      attr_name, (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
}

bool QueryLayoutBuffer::hasBufferLayout(const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
  return getGLResource()->getLayoutManager().hasBufferLayout(
      (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
}

gfx::BufferAttrType QueryLayoutBuffer::getAttributeType(
    const std::string& attr_name,
    const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(buffer_resource_ && (!layout_ptr || layout_ptr->hasBeenConverted()));
  return getGLResource()->getLayoutManager().getAttributeType(
      attr_name, (layout_ptr ? layout_ptr->getBufferLayout() : nullptr));
}

gfx::TypeGLSLShPtr QueryLayoutBuffer::getAttributeTypeGLSL(
    const std::string& attr_name,
    const QueryDataLayoutShPtr& layout_ptr) const {
  CHECK(buffer_resource_ && (!layout_ptr || layout_ptr->hasBeenConverted()));
  return getGLResource()->getLayoutManager().getAttributeTypeGLSL(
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
  const auto buffer_type = buffer_resource_->getType();
  if (buffer_type == gfx::BufferType::kVertexBuffer) {
    gfx_compatible_layout = query_data_layout_ptr->convertToBufferLayout();
  } else {
    CHECK(buffer_type == gfx::BufferType::kShaderStorageBuffer ||
          buffer_type == gfx::BufferType::kUniformBuffer)
        << buffer_type;
    gfx_compatible_layout = query_data_layout_ptr->convertToSSBOLayout();
  }

  uint64_t bytes_per_vertex = gfx_compatible_layout->getNumBytesPerItem();
  RUNTIME_EX_ASSERT(used_bytes % bytes_per_vertex == 0,
                    "QueryLayoutBuffer " + std::to_string(getGpuId()) +
                        ": Buffer layout bytes-per-vertex " +
                        std::to_string(bytes_per_vertex) +
                        " does not align with the number of used bytes in the buffer: " +
                        std::to_string(used_bytes) + ".");

  CHECK(buffer_resource_);
  getGLResource()->getLayoutManager().replaceBufferLayoutAtOffset(
      gfx_compatible_layout, used_bytes, offset_bytes);
  query_data_layout_ptr_ = query_data_layout_ptr;
}

void QueryLayoutBuffer::create(void* data,
                               const uint64_t num_bytes,
                               const gfx::BufferLayoutShPtr& layout_ptr) {
  CHECK(buffer_resource_);
  getGLResource()->createWithLayout(data, num_bytes, layout_ptr);
  setUsedBytes(num_bytes);
}

void QueryLayoutBuffer::deleteAllQueryDataLayouts() {
  query_data_layout_ptr_ = nullptr;
  getGLResource()->getLayoutManager().deleteAllBufferLayouts();
}

QueryLayoutBuffer::QueryLayoutBuffer(gfx::ResourceManager& resource_mgr,
                                     const gfx::BufferType buffer_type,
                                     const uint64_t num_bytes)
    : QueryBuffer(resource_mgr, buffer_type, num_bytes) {
  // TODO(croot): is there a clever way we can enforce this at compile time?
  CHECK(gfx::is_layout_compatible_buffer(buffer_type)) << buffer_type;
}

QueryVertexBuffer::QueryVertexBuffer(gfx::ResourceManager& resource_mgr,
                                     const uint64_t num_bytes)
    : QueryLayoutBuffer(resource_mgr, gfx::BufferType::kVertexBuffer, num_bytes) {}

uint32_t QueryVertexBuffer::numVertices(const QueryDataLayoutShPtr& layout_ptr) const {
  auto* buffer_resource = getVertexBufferPtr();
  CHECK(!layout_ptr || layout_ptr->hasBeenConverted());
  return (buffer_resource ? buffer_resource->getLayoutManager().numItems(
                                layout_ptr ? layout_ptr->getBufferLayout() : nullptr)
                          : 0);
}

QueryIndexBuffer::QueryIndexBuffer(gfx::ResourceManager& resource_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(resource_mgr, gfx::BufferType::kIndexBuffer, num_bytes) {}

QueryIndexBuffer::QueryIndexBuffer(gfx::ResourceManager& resource_mgr,
                                   const std::vector<uint32_t>& items)
    : QueryBuffer(resource_mgr,
                  gfx::BufferType::kIndexBuffer,
                  items.size() * sizeof(uint32_t)) {
  CHECK(buffer_resource_);
  CHECK_EQ(buffer_resource_->getType(), gfx::BufferType::kIndexBuffer);
  auto* index_buffer = static_cast<gfx::IndexBuffer*>(buffer_resource_.get());
  index_buffer->create(items);
}

uint32_t QueryIndexBuffer::numItems() const {
  auto* buffer_resource = getIndexBufferPtr();
  return (buffer_resource ? buffer_resource->numItems() : 0);
}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(gfx::ResourceManager& resource_mgr,
                                                   const uint64_t num_bytes)
    : QueryLayoutBuffer(resource_mgr, gfx::BufferType::kShaderStorageBuffer, num_bytes) {}

QueryIndirectVbo::QueryIndirectVbo(gfx::ResourceManager& resource_mgr,
                                   const uint64_t num_bytes)
    : QueryBuffer(resource_mgr, gfx::BufferType::kIndirectDrawVertexBuffer, num_bytes) {}

QueryIndirectVbo::QueryIndirectVbo(gfx::ResourceManager& resource_mgr,
                                   const std::vector<gfx::IndirectDrawVertexData>& items)
    : QueryBuffer(resource_mgr,
                  gfx::BufferType::kIndirectDrawVertexBuffer,
                  items.size() * sizeof(gfx::IndirectDrawVertexData)) {
  CHECK(buffer_resource_);
  CHECK_EQ(buffer_resource_->getType(), gfx::BufferType::kIndirectDrawVertexBuffer);
  auto* indirect_vbo =
      static_cast<gfx::IndirectDrawVertexBuffer*>(buffer_resource_.get());
  indirect_vbo->create(items);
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
    : QueryBuffer(resource_mgr,
                  gfx::BufferType::kIndirectDrawIndexBuffer,
                  items.size() * sizeof(gfx::IndirectDrawIndexData)) {
  CHECK(buffer_resource_);
  CHECK_EQ(buffer_resource_->getType(), gfx::BufferType::kIndirectDrawIndexBuffer);
  auto* indirect_ibo = static_cast<gfx::IndirectDrawIndexBuffer*>(buffer_resource_.get());
  indirect_ibo->create(items);
}

uint32_t QueryIndirectIbo::numItems() const {
  auto* buffer_resource = getIndirectIboPtr();
  return (buffer_resource ? buffer_resource->numItems() : 0);
}

}  // namespace QueryRenderer
