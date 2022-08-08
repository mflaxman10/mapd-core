#pragma once

#include <gtest/gtest.h>

#include "GfxDriver/ShaderCompiler/Types.h"

namespace gfx {

testing::AssertionResult validate_shader_caches(const ShaderCacheShPtrVector& caches);

}  // namespace gfx
