#pragma once

#include <glslang/Public/ShaderLang.h>

/**
 * Contents of this file and its complement ResourceLimits.cpp are taken
 * from the command line glslang validation wrapper application, and can be
 * found here: https://github.com/KhronosGroup/glslang/tree/master/StandAlone
 * */

namespace gfx {

// These are the default resources for TBuiltInResources, used for both
//  - parsing this string for the case where the user didn't supply one,
//  - dumping out a template for user construction of a config file.
extern const TBuiltInResource DefaultTBuiltInResource;

// Returns TBuiltInResource as a human-readable string.
std::string GetTBuiltInResourceString(const TBuiltInResource& resource);

// Decodes the resource limits from |config| to |resources|.
void DecodeResourceLimits(TBuiltInResource* resources, char* config);

}  // namespace gfx
