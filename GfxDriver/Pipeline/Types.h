#pragma once

#include <cstdint>
#include <memory>

namespace gfx {

class PipelineDescriptor;
using PipelineDescriptorUqPtr = std::unique_ptr<PipelineDescriptor>;

struct PrimitiveAssemblyAttrInfo;
struct PushConstantRange;
class PushConstantRanges;

using ShaderGroupHandle = uint8_t;

}  // namespace gfx
