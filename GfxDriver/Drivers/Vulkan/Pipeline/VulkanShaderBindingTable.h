#pragma once

#include "GfxDriver/Pipeline/ShaderBindingTable.h"

#include <array>

#include <vulkan/vulkan.h>

#include "GfxDriver/Pipeline/Pipeline.h"

namespace gfx {

class VulkanShaderBindingTable : public ShaderBindingTable {
 public:
  explicit VulkanShaderBindingTable(const RaytracingPipeline& pipeline);
  ~VulkanShaderBindingTable() override;

  const StridedDeviceAddressRegion& getRegion(Entry entry) const override;

 private:
  const DeviceContext& device_;
  std::array<StridedDeviceAddressRegion, Entry::kCount> regions_;
  HostVisibleBufferWrapperUqPtr buffer_;
};

}  // namespace gfx
