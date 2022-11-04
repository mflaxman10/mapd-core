#pragma once

#include <memory>

namespace gfx {

class PipelineDescriptor;
using PipelineDescriptorUqPtr = std::unique_ptr<PipelineDescriptor>;

struct PrimitiveAssemblyAttrInfo;
struct PushConstantRange;
class PushConstantRanges;

}  // namespace gfx
