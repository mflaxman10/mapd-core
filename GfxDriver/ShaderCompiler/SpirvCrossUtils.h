#ifndef GFXDRIVER_SHADER_COMPILER_SPIRV_CROSS_UTILS_H_
#define GFXDRIVER_SHADER_COMPILER_SPIRV_CROSS_UTILS_H_

#include <ostream>
#include <spirv_cross/spirv_cross.hpp>

namespace GfxDriver {

void write_spirv_reflection(std::ostream&, spirv_cross::Compiler&);

}

#endif  // GFXDRIVER_SHADER_COMPILER_SPIRV_CROSS_UTILS_H_
