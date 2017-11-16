/*
 * Copyright 2017 MapD Technologies, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "../RenderAllocator.h"
#include "../../GpuInitGroups.h"

#ifdef HAVE_RENDERING
#include <QueryRenderer/QueryRenderManager.h>
#include <QueryRenderer/QueryDataLayout.h>
#endif  // HAVE_RENDERING

#include <glog/logging.h>

RenderAllocator::RenderAllocator(int8_t* preallocated_ptr,
                                 const size_t preallocated_size,
                                 const unsigned block_size_x,
                                 const unsigned grid_size_x)
    : preallocated_ptr_(preallocated_ptr),
      preallocated_size_(preallocated_size),
      crt_chunk_offset_bytes_(0),
      crt_allocated_bytes_(0) {
#ifdef HAVE_CUDA
  init_render_buffer_on_device(
      reinterpret_cast<int64_t*>(preallocated_ptr_), preallocated_size_ / 8, block_size_x, grid_size_x);
#else
  CHECK(false);
#endif
}

CUdeviceptr RenderAllocator::alloc(const size_t bytes) {
  auto ptr = preallocated_ptr_ + crt_allocated_bytes_;
  crt_allocated_bytes_ += bytes;
  if (crt_allocated_bytes_ <= preallocated_size_) {
    return reinterpret_cast<CUdeviceptr>(ptr);
  }

  // reset the current allocated bytes for a proper
  // error resolution
  crt_allocated_bytes_ = 0;
  throw OutOfRenderMemory();
}

void RenderAllocator::markChunkComplete() {
  crt_chunk_offset_bytes_ = crt_allocated_bytes_;
}

size_t RenderAllocator::getCurrentChunkOffset() const {
  return crt_chunk_offset_bytes_;
}

size_t RenderAllocator::getCurrentChunkSize() const {
  return crt_allocated_bytes_ - crt_chunk_offset_bytes_;
}

size_t RenderAllocator::getAllocatedSize() const {
  return crt_allocated_bytes_;
}

int8_t* RenderAllocator::getBasePtr() const {
  return preallocated_ptr_;
}

RenderAllocatorMap::RenderAllocatorMap(::CudaMgr_Namespace::CudaMgr* cuda_mgr,
                                       ::QueryRenderer::QueryRenderManager* render_manager,
                                       const unsigned block_size_x,
                                       const unsigned grid_size_x)
    : cuda_mgr_(cuda_mgr), render_manager_(render_manager) {
  CHECK(cuda_mgr_ && render_manager_);

#ifdef HAVE_RENDERING
  int numDevices = static_cast<int>(render_manager_->getNumGpus());
  for (int i = 0; i < numDevices; ++i) {
    auto cudaHandle = render_manager_->getCudaHandle(i);
    render_allocator_map_.emplace_back(
        static_cast<int8_t*>(cudaHandle.handle), cudaHandle.numBytes, block_size_x, grid_size_x);
  }
#endif
}

RenderAllocatorMap::~RenderAllocatorMap() {
#ifdef HAVE_RENDERING
  for (size_t i = 0; i < render_allocator_map_.size(); ++i) {
    render_manager_->setCudaHandleUsedBytes(i, 0, nullptr);
  }
#endif
}

RenderAllocator* RenderAllocatorMap::getRenderAllocator(size_t device_id) {
  return (*this)[device_id];
}

RenderAllocator* RenderAllocatorMap::operator[](size_t device_id) {
  CHECK(device_id < render_allocator_map_.size())
      << "Device id " << device_id << " not found in RenderAllocatorMap. Only " << render_allocator_map_.size()
      << " devices available.";

  return &render_allocator_map_[device_id];
}

void RenderAllocatorMap::setDataLayout(const std::shared_ptr<::QueryRenderer::QueryDataLayout>& query_data_layout) {
#ifdef HAVE_RENDERING
  for (size_t i = 0; i < render_allocator_map_.size(); ++i) {
    render_manager_->setCudaBufferDataLayout(i,
                                             render_allocator_map_[i].getCurrentChunkOffset(),
                                             render_allocator_map_[i].getCurrentChunkSize(),
                                             query_data_layout);
    render_allocator_map_[i].markChunkComplete();
  }
#endif
}

void RenderAllocatorMap::prepForRendering(const std::shared_ptr<::QueryRenderer::QueryDataLayout>& query_data_layout) {
#ifdef HAVE_RENDERING
  // NOTE: the query_data_layout argument is deprecated
  // TODO(croot): remove the query_data_layout when deprecation is complete
  for (size_t i = 0; i < render_allocator_map_.size(); ++i) {
    render_manager_->setCudaHandleUsedBytes(i, render_allocator_map_[i].getAllocatedSize(), query_data_layout);
  }

  render_allocator_map_.clear();
#endif
}
