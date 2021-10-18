#pragma once

#include <glslang/Public/ShaderLang.h>

// handle versioning change from 8 to 11+
// this symbol is only defined in the older versions
// if it does not exist, look for the new header
#ifdef GLSLANG_MINOR_VERSION
#define GLSLANG_VERSION_GREATER_OR_EQUAL_TO(major, minor, patch) false
#else
#include <glslang/build_info.h>
#endif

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

// Returns the DefaultTBuiltInResource as a human-readable string.
std::string GetDefaultTBuiltInResourceString();

// Decodes the resource limits from |config| to |resources|.
void DecodeResourceLimits(TBuiltInResource* resources, char* config);

}  // namespace gfx
