#pragma once

#include <cstdint>
#include <memory>

namespace gfx {

class PipelineDescriptor;
using PipelineDescriptorUqPtr = std::unique_ptr<PipelineDescriptor>;

struct PrimitiveAssemblyAttrInfo;
struct PushConstantRange;
class PushConstantRanges;

class ShaderBindingTable;
using ShaderBindingTableUqPtr = std::unique_ptr<ShaderBindingTable>;

}  // namespace gfx
