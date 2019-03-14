#ifndef VKSANDBOX_RESOURCE_LIMITS_H_
#define VKSANDBOX_RESOURCE_LIMITS_H_

#include <glslang/Public/ShaderLang.h>

/**
 * Contents of this file and its complement ResourceLimits.cpp are taken
 * from the command line glslang validation wrapper application, and can be
 * found here: https://github.com/KhronosGroup/glslang/tree/master/StandAlone
 * */

namespace GfxDriver {
namespace ShaderCompiler {

// These are the default resources for TBuiltInResources, used for both
//  - parsing this string for the case where the user didn't supply one,
//  - dumping out a template for user construction of a config file.
extern const TBuiltInResource DefaultTBuiltInResource;

// Returns the DefaultTBuiltInResource as a human-readable string.
std::string GetDefaultTBuiltInResourceString();

// Decodes the resource limits from |config| to |resources|.
void DecodeResourceLimits(TBuiltInResource* resources, char* config);

}  // namespace ShaderCompiler
}  // namespace GfxDriver

#endif  // VKSANDBOX_RESOURCE_LIMITS_H_