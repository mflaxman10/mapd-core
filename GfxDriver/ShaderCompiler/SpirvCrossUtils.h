#pragma once

#include <ostream>

#include <spirv_cross/spirv_cross.hpp>

namespace gfx {

void write_spirv_reflection(std::ostream&, spirv_cross::Compiler&);

}