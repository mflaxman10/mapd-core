/*
 * Copyright 2023 HEAVY.AI, Inc.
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

#include "QueryRenderer/SlabAddressTable.h"
#include "GfxDriver/DeviceContext.h"

namespace QueryRenderer {

SlabAddressTable::SlabAddressTable(gfx::ResourceManager& resource_mgr)
    : resource_mgr_{resource_mgr} {
  table_buffer_ = resource_mgr_.createBuffer("SLAB_ADDRESS_TABLE",
                                             {gfx::BufferType::kUniformBuffer,
                                              sizeof(Table),
                                              gfx::BufferUsageBits::kNone,
                                              gfx::BufferAccessType::kHostVisible});
  CHECK(table_buffer_);
}

SlabAddressTable::~SlabAddressTable() {
  destroyResources();
}

const gfx::BufferWrapper* SlabAddressTable::getTableBuffer() const {
  CHECK(table_buffer_);
  return table_buffer_.get();
}

void SlabAddressTable::reset() {
  // debugging
  VLOG(1) << "Resetting Slab Address Table for GPU "
          << resource_mgr_.getDeviceContext().getGpuId();

  destroyWrapperBuffers();

  // fill table with invalid entries
  std::memset(table_.entries, 0xFF, sizeof(Table));
}

void SlabAddressTable::addEntry(const uint64_t cuda_addr,
                                const uint64_t num_bytes,
                                const int exported_fd) {
// support up to kTableLen - 1 slabs
// last table entries must remain as UINT64_MAX to terminate
// the loop in the GLSL lookup function
// @TODO something better
#if 0
  RUNTIME_EX_ASSERT(
      wrapper_buffers_.size() < kTableLen - 1,
      "Exceeded maximum number of supported slabs for Slab Address Table on GPU " +
          std::to_string(resource_mgr_.getDeviceContext().getGpuId()));
#else
  if (wrapper_buffers_.size() >= kTableLen - 1) {
    // @TODO(se)
    // for now just ignore this addEntry request to avoid having to fail
    // nothing is using the table yet, and this code is going to change!
    // one more comment line just to touch the build 7/18/23
    LOG(WARNING) << "Ignoring SlabAddressTable entry!";
    close(exported_fd);
    return;
  }
#endif

  // create the wrapper buffer
  gfx::BufferWrapperUqPtr wrapper_buffer;
  try {
    wrapper_buffer =
        resource_mgr_.createBuffer("Slab Wrapper",
                                   {gfx::BufferType::kShaderStorageBuffer,
                                    num_bytes,
                                    gfx::BufferUsageBits::kStorageBufferBit |
                                        gfx::BufferUsageBits::kTransferDestBit |
                                        gfx::BufferUsageBits::kDeviceAddressBit,
                                    gfx::BufferAccessType::kDeviceLocal,
                                    exported_fd});
  } catch (std::exception&) {
    // close the file descriptor before throwing further
    close(exported_fd);

    // reset the table
    reset();

    // and then...
    throw;
  }

  // get the Vulkan buffer base address
  auto const vulkan_addr = wrapper_buffer->getBuffer().getDeviceAddress();
  CHECK(vulkan_addr);

  // store addresses
  table_.entries[wrapper_buffers_.size()] = {cuda_addr, vulkan_addr};

  // debugging
  VLOG(1) << "  Adding Slab: CUDA " << (void*)cuda_addr << ", Vulkan "
          << (void*)vulkan_addr;

  // store wrapper buffer
  wrapper_buffers_.emplace_back(std::move(wrapper_buffer));
}

void SlabAddressTable::finalizeAndUpdateBuffer() {
  // debugging
  VLOG(1) << "  Found " << wrapper_buffers_.size() << " slabs";

  // update uniform buffer
  CHECK(table_buffer_);
  table_buffer_->updateSubData(&table_, sizeof(Table), 0);
}

void SlabAddressTable::destroyWrapperBuffers() {
  // destroy wrapper buffers only
  for (auto& wrapper_buffer : wrapper_buffers_) {
    if (wrapper_buffer) {
      resource_mgr_.destroyBuffer(std::move(wrapper_buffer));
    }
  }
  wrapper_buffers_.clear();
}

void SlabAddressTable::destroyResources() {
  destroyWrapperBuffers();

  // destroy uniform buffer
  if (table_buffer_) {
    resource_mgr_.destroyBuffer(std::move(table_buffer_));
  }
}

}  // namespace QueryRenderer
