#include "GfxDriver/ShaderCompiler/ResourceLimits.h"

#include <sstream>

namespace gfx {

const TBuiltInResource DefaultTBuiltInResource = {
    /* .MaxLights = */ 32,
    /* .MaxClipPlanes = */ 6,
    /* .MaxTextureUnits = */ 32,
    /* .MaxTextureCoords = */ 32,
    /* .MaxVertexAttribs = */ 64,
    /* .MaxVertexUniformComponents = */ 4096,
    /* .MaxVaryingFloats = */ 64,
    /* .MaxVertexTextureImageUnits = */ 32,
    /* .MaxCombinedTextureImageUnits = */ 80,
    /* .MaxTextureImageUnits = */ 32,
    /* .MaxFragmentUniformComponents = */ 4096,
    /* .MaxDrawBuffers = */ 32,
    /* .MaxVertexUniformVectors = */ 128,
    /* .MaxVaryingVectors = */ 8,
    /* .MaxFragmentUniformVectors = */ 16,
    /* .MaxVertexOutputVectors = */ 16,
    /* .MaxFragmentInputVectors = */ 15,
    /* .MinProgramTexelOffset = */ -8,
    /* .MaxProgramTexelOffset = */ 7,
    /* .MaxClipDistances = */ 8,
    /* .MaxComputeWorkGroupCountX = */ 65535,
    /* .MaxComputeWorkGroupCountY = */ 65535,
    /* .MaxComputeWorkGroupCountZ = */ 65535,
    /* .MaxComputeWorkGroupSizeX = */ 1024,
    /* .MaxComputeWorkGroupSizeY = */ 1024,
    /* .MaxComputeWorkGroupSizeZ = */ 64,
    /* .MaxComputeUniformComponents = */ 1024,
    /* .MaxComputeTextureImageUnits = */ 16,
    /* .MaxComputeImageUniforms = */ 8,
    /* .MaxComputeAtomicCounters = */ 8,
    /* .MaxComputeAtomicCounterBuffers = */ 1,
    /* .MaxVaryingComponents = */ 60,
    /* .MaxVertexOutputComponents = */ 64,
    /* .MaxGeometryInputComponents = */ 64,
    /* .MaxGeometryOutputComponents = */ 128,
    /* .MaxFragmentInputComponents = */ 128,
    /* .MaxImageUnits = */ 8,
    /* .MaxCombinedImageUnitsAndFragmentOutputs = */ 8,
    /* .MaxCombinedShaderOutputResources = */ 8,
    /* .MaxImageSamples = */ 0,
    /* .MaxVertexImageUniforms = */ 0,
    /* .MaxTessControlImageUniforms = */ 0,
    /* .MaxTessEvaluationImageUniforms = */ 0,
    /* .MaxGeometryImageUniforms = */ 0,
    /* .MaxFragmentImageUniforms = */ 8,
    /* .MaxCombinedImageUniforms = */ 8,
    /* .MaxGeometryTextureImageUnits = */ 16,
    /* .MaxGeometryOutputVertices = */ 256,
    /* .MaxGeometryTotalOutputComponents = */ 1024,
    /* .MaxGeometryUniformComponents = */ 1024,
    /* .MaxGeometryVaryingComponents = */ 64,
    /* .MaxTessControlInputComponents = */ 128,
    /* .MaxTessControlOutputComponents = */ 128,
    /* .MaxTessControlTextureImageUnits = */ 16,
    /* .MaxTessControlUniformComponents = */ 1024,
    /* .MaxTessControlTotalOutputComponents = */ 4096,
    /* .MaxTessEvaluationInputComponents = */ 128,
    /* .MaxTessEvaluationOutputComponents = */ 128,
    /* .MaxTessEvaluationTextureImageUnits = */ 16,
    /* .MaxTessEvaluationUniformComponents = */ 1024,
    /* .MaxTessPatchComponents = */ 120,
    /* .MaxPatchVertices = */ 32,
    /* .MaxTessGenLevel = */ 64,
    /* .MaxViewports = */ 16,
    /* .MaxVertexAtomicCounters = */ 0,
    /* .MaxTessControlAtomicCounters = */ 0,
    /* .MaxTessEvaluationAtomicCounters = */ 0,
    /* .MaxGeometryAtomicCounters = */ 0,
    /* .MaxFragmentAtomicCounters = */ 8,
    /* .MaxCombinedAtomicCounters = */ 8,
    /* .MaxAtomicCounterBindings = */ 1,
    /* .MaxVertexAtomicCounterBuffers = */ 0,
    /* .MaxTessControlAtomicCounterBuffers = */ 0,
    /* .MaxTessEvaluationAtomicCounterBuffers = */ 0,
    /* .MaxGeometryAtomicCounterBuffers = */ 0,
    /* .MaxFragmentAtomicCounterBuffers = */ 1,
    /* .MaxCombinedAtomicCounterBuffers = */ 1,
    /* .MaxAtomicCounterBufferSize = */ 16384,
    /* .MaxTransformFeedbackBuffers = */ 4,
    /* .MaxTransformFeedbackInterleavedComponents = */ 64,
    /* .MaxCullDistances = */ 8,
    /* .MaxCombinedClipAndCullDistances = */ 8,
    /* .MaxSamples = */ 4,
    /* .maxMeshOutputVerticesNV = */ 256,
    /* .maxMeshOutputPrimitivesNV = */ 512,
    /* .maxMeshWorkGroupSizeX_NV = */ 32,
    /* .maxMeshWorkGroupSizeY_NV = */ 1,
    /* .maxMeshWorkGroupSizeZ_NV = */ 1,
    /* .maxTaskWorkGroupSizeX_NV = */ 32,
    /* .maxTaskWorkGroupSizeY_NV = */ 1,
    /* .maxTaskWorkGroupSizeZ_NV = */ 1,
    /* .maxMeshViewCountNV = */ 4,

    /* .limits = */
    {
        /* .nonInductiveForLoops = */ 1,
        /* .whileLoops = */ 1,
        /* .doWhileLoops = */ 1,
        /* .generalUniformIndexing = */ 1,
        /* .generalAttributeMatrixVectorIndexing = */ 1,
        /* .generalVaryingIndexing = */ 1,
        /* .generalSamplerIndexing = */ 1,
        /* .generalVariableIndexing = */ 1,
        /* .generalConstantMatrixVectorIndexing = */ 1,
    }};

std::string GetDefaultTBuiltInResourceString() {
  std::ostringstream ostream;

  ostream << "MaxLights " << DefaultTBuiltInResource.maxLights << "\n"
          << "MaxClipPlanes " << DefaultTBuiltInResource.maxClipPlanes << "\n"
          << "MaxTextureUnits " << DefaultTBuiltInResource.maxTextureUnits << "\n"
          << "MaxTextureCoords " << DefaultTBuiltInResource.maxTextureCoords << "\n"
          << "MaxVertexAttribs " << DefaultTBuiltInResource.maxVertexAttribs << "\n"
          << "MaxVertexUniformComponents "
          << DefaultTBuiltInResource.maxVertexUniformComponents << "\n"
          << "MaxVaryingFloats " << DefaultTBuiltInResource.maxVaryingFloats << "\n"
          << "MaxVertexTextureImageUnits "
          << DefaultTBuiltInResource.maxVertexTextureImageUnits << "\n"
          << "MaxCombinedTextureImageUnits "
          << DefaultTBuiltInResource.maxCombinedTextureImageUnits << "\n"
          << "MaxTextureImageUnits " << DefaultTBuiltInResource.maxTextureImageUnits
          << "\n"
          << "MaxFragmentUniformComponents "
          << DefaultTBuiltInResource.maxFragmentUniformComponents << "\n"
          << "MaxDrawBuffers " << DefaultTBuiltInResource.maxDrawBuffers << "\n"
          << "MaxVertexUniformVectors " << DefaultTBuiltInResource.maxVertexUniformVectors
          << "\n"
          << "MaxVaryingVectors " << DefaultTBuiltInResource.maxVaryingVectors << "\n"
          << "MaxFragmentUniformVectors "
          << DefaultTBuiltInResource.maxFragmentUniformVectors << "\n"
          << "MaxVertexOutputVectors " << DefaultTBuiltInResource.maxVertexOutputVectors
          << "\n"
          << "MaxFragmentInputVectors " << DefaultTBuiltInResource.maxFragmentInputVectors
          << "\n"
          << "MinProgramTexelOffset " << DefaultTBuiltInResource.minProgramTexelOffset
          << "\n"
          << "MaxProgramTexelOffset " << DefaultTBuiltInResource.maxProgramTexelOffset
          << "\n"
          << "MaxClipDistances " << DefaultTBuiltInResource.maxClipDistances << "\n"
          << "MaxComputeWorkGroupCountX "
          << DefaultTBuiltInResource.maxComputeWorkGroupCountX << "\n"
          << "MaxComputeWorkGroupCountY "
          << DefaultTBuiltInResource.maxComputeWorkGroupCountY << "\n"
          << "MaxComputeWorkGroupCountZ "
          << DefaultTBuiltInResource.maxComputeWorkGroupCountZ << "\n"
          << "MaxComputeWorkGroupSizeX "
          << DefaultTBuiltInResource.maxComputeWorkGroupSizeX << "\n"
          << "MaxComputeWorkGroupSizeY "
          << DefaultTBuiltInResource.maxComputeWorkGroupSizeY << "\n"
          << "MaxComputeWorkGroupSizeZ "
          << DefaultTBuiltInResource.maxComputeWorkGroupSizeZ << "\n"
          << "MaxComputeUniformComponents "
          << DefaultTBuiltInResource.maxComputeUniformComponents << "\n"
          << "MaxComputeTextureImageUnits "
          << DefaultTBuiltInResource.maxComputeTextureImageUnits << "\n"
          << "MaxComputeImageUniforms " << DefaultTBuiltInResource.maxComputeImageUniforms
          << "\n"
          << "MaxComputeAtomicCounters "
          << DefaultTBuiltInResource.maxComputeAtomicCounters << "\n"
          << "MaxComputeAtomicCounterBuffers "
          << DefaultTBuiltInResource.maxComputeAtomicCounterBuffers << "\n"
          << "MaxVaryingComponents " << DefaultTBuiltInResource.maxVaryingComponents
          << "\n"
          << "MaxVertexOutputComponents "
          << DefaultTBuiltInResource.maxVertexOutputComponents << "\n"
          << "MaxGeometryInputComponents "
          << DefaultTBuiltInResource.maxGeometryInputComponents << "\n"
          << "MaxGeometryOutputComponents "
          << DefaultTBuiltInResource.maxGeometryOutputComponents << "\n"
          << "MaxFragmentInputComponents "
          << DefaultTBuiltInResource.maxFragmentInputComponents << "\n"
          << "MaxImageUnits " << DefaultTBuiltInResource.maxImageUnits << "\n"
          << "MaxCombinedImageUnitsAndFragmentOutputs "
          << DefaultTBuiltInResource.maxCombinedImageUnitsAndFragmentOutputs << "\n"
          << "MaxCombinedShaderOutputResources "
          << DefaultTBuiltInResource.maxCombinedShaderOutputResources << "\n"
          << "MaxImageSamples " << DefaultTBuiltInResource.maxImageSamples << "\n"
          << "MaxVertexImageUniforms " << DefaultTBuiltInResource.maxVertexImageUniforms
          << "\n"
          << "MaxTessControlImageUniforms "
          << DefaultTBuiltInResource.maxTessControlImageUniforms << "\n"
          << "MaxTessEvaluationImageUniforms "
          << DefaultTBuiltInResource.maxTessEvaluationImageUniforms << "\n"
          << "MaxGeometryImageUniforms "
          << DefaultTBuiltInResource.maxGeometryImageUniforms << "\n"
          << "MaxFragmentImageUniforms "
          << DefaultTBuiltInResource.maxFragmentImageUniforms << "\n"
          << "MaxCombinedImageUniforms "
          << DefaultTBuiltInResource.maxCombinedImageUniforms << "\n"
          << "MaxGeometryTextureImageUnits "
          << DefaultTBuiltInResource.maxGeometryTextureImageUnits << "\n"
          << "MaxGeometryOutputVertices "
          << DefaultTBuiltInResource.maxGeometryOutputVertices << "\n"
          << "MaxGeometryTotalOutputComponents "
          << DefaultTBuiltInResource.maxGeometryTotalOutputComponents << "\n"
          << "MaxGeometryUniformComponents "
          << DefaultTBuiltInResource.maxGeometryUniformComponents << "\n"
          << "MaxGeometryVaryingComponents "
          << DefaultTBuiltInResource.maxGeometryVaryingComponents << "\n"
          << "MaxTessControlInputComponents "
          << DefaultTBuiltInResource.maxTessControlInputComponents << "\n"
          << "MaxTessControlOutputComponents "
          << DefaultTBuiltInResource.maxTessControlOutputComponents << "\n"
          << "MaxTessControlTextureImageUnits "
          << DefaultTBuiltInResource.maxTessControlTextureImageUnits << "\n"
          << "MaxTessControlUniformComponents "
          << DefaultTBuiltInResource.maxTessControlUniformComponents << "\n"
          << "MaxTessControlTotalOutputComponents "
          << DefaultTBuiltInResource.maxTessControlTotalOutputComponents << "\n"
          << "MaxTessEvaluationInputComponents "
          << DefaultTBuiltInResource.maxTessEvaluationInputComponents << "\n"
          << "MaxTessEvaluationOutputComponents "
          << DefaultTBuiltInResource.maxTessEvaluationOutputComponents << "\n"
          << "MaxTessEvaluationTextureImageUnits "
          << DefaultTBuiltInResource.maxTessEvaluationTextureImageUnits << "\n"
          << "MaxTessEvaluationUniformComponents "
          << DefaultTBuiltInResource.maxTessEvaluationUniformComponents << "\n"
          << "MaxTessPatchComponents " << DefaultTBuiltInResource.maxTessPatchComponents
          << "\n"
          << "MaxPatchVertices " << DefaultTBuiltInResource.maxPatchVertices << "\n"
          << "MaxTessGenLevel " << DefaultTBuiltInResource.maxTessGenLevel << "\n"
          << "MaxViewports " << DefaultTBuiltInResource.maxViewports << "\n"
          << "MaxVertexAtomicCounters " << DefaultTBuiltInResource.maxVertexAtomicCounters
          << "\n"
          << "MaxTessControlAtomicCounters "
          << DefaultTBuiltInResource.maxTessControlAtomicCounters << "\n"
          << "MaxTessEvaluationAtomicCounters "
          << DefaultTBuiltInResource.maxTessEvaluationAtomicCounters << "\n"
          << "MaxGeometryAtomicCounters "
          << DefaultTBuiltInResource.maxGeometryAtomicCounters << "\n"
          << "MaxFragmentAtomicCounters "
          << DefaultTBuiltInResource.maxFragmentAtomicCounters << "\n"
          << "MaxCombinedAtomicCounters "
          << DefaultTBuiltInResource.maxCombinedAtomicCounters << "\n"
          << "MaxAtomicCounterBindings "
          << DefaultTBuiltInResource.maxAtomicCounterBindings << "\n"
          << "MaxVertexAtomicCounterBuffers "
          << DefaultTBuiltInResource.maxVertexAtomicCounterBuffers << "\n"
          << "MaxTessControlAtomicCounterBuffers "
          << DefaultTBuiltInResource.maxTessControlAtomicCounterBuffers << "\n"
          << "MaxTessEvaluationAtomicCounterBuffers "
          << DefaultTBuiltInResource.maxTessEvaluationAtomicCounterBuffers << "\n"
          << "MaxGeometryAtomicCounterBuffers "
          << DefaultTBuiltInResource.maxGeometryAtomicCounterBuffers << "\n"
          << "MaxFragmentAtomicCounterBuffers "
          << DefaultTBuiltInResource.maxFragmentAtomicCounterBuffers << "\n"
          << "MaxCombinedAtomicCounterBuffers "
          << DefaultTBuiltInResource.maxCombinedAtomicCounterBuffers << "\n"
          << "MaxAtomicCounterBufferSize "
          << DefaultTBuiltInResource.maxAtomicCounterBufferSize << "\n"
          << "MaxTransformFeedbackBuffers "
          << DefaultTBuiltInResource.maxTransformFeedbackBuffers << "\n"
          << "MaxTransformFeedbackInterleavedComponents "
          << DefaultTBuiltInResource.maxTransformFeedbackInterleavedComponents << "\n"
          << "MaxCullDistances " << DefaultTBuiltInResource.maxCullDistances << "\n"
          << "MaxCombinedClipAndCullDistances "
          << DefaultTBuiltInResource.maxCombinedClipAndCullDistances << "\n"
          << "MaxSamples " << DefaultTBuiltInResource.maxSamples << "\n"
#ifdef NV_EXTENSIONS
          << "MaxMeshOutputVerticesNV " << DefaultTBuiltInResource.maxMeshOutputVerticesNV
          << "\n"
          << "MaxMeshOutputPrimitivesNV "
          << DefaultTBuiltInResource.maxMeshOutputPrimitivesNV << "\n"
          << "MaxMeshWorkGroupSizeX_NV "
          << DefaultTBuiltInResource.maxMeshWorkGroupSizeX_NV << "\n"
          << "MaxMeshWorkGroupSizeY_NV "
          << DefaultTBuiltInResource.maxMeshWorkGroupSizeY_NV << "\n"
          << "MaxMeshWorkGroupSizeZ_NV "
          << DefaultTBuiltInResource.maxMeshWorkGroupSizeZ_NV << "\n"
          << "MaxTaskWorkGroupSizeX_NV "
          << DefaultTBuiltInResource.maxTaskWorkGroupSizeX_NV << "\n"
          << "MaxTaskWorkGroupSizeY_NV "
          << DefaultTBuiltInResource.maxTaskWorkGroupSizeY_NV << "\n"
          << "MaxTaskWorkGroupSizeZ_NV "
          << DefaultTBuiltInResource.maxTaskWorkGroupSizeZ_NV << "\n"
          << "MaxMeshViewCountNV " << DefaultTBuiltInResource.maxMeshViewCountNV << "\n"
#endif
          << "nonInductiveForLoops "
          << DefaultTBuiltInResource.limits.nonInductiveForLoops << "\n"
          << "whileLoops " << DefaultTBuiltInResource.limits.whileLoops << "\n"
          << "doWhileLoops " << DefaultTBuiltInResource.limits.doWhileLoops << "\n"
          << "generalUniformIndexing "
          << DefaultTBuiltInResource.limits.generalUniformIndexing << "\n"
          << "generalAttributeMatrixVectorIndexing "
          << DefaultTBuiltInResource.limits.generalAttributeMatrixVectorIndexing << "\n"
          << "generalVaryingIndexing "
          << DefaultTBuiltInResource.limits.generalVaryingIndexing << "\n"
          << "generalSamplerIndexing "
          << DefaultTBuiltInResource.limits.generalSamplerIndexing << "\n"
          << "generalVariableIndexing "
          << DefaultTBuiltInResource.limits.generalVariableIndexing << "\n"
          << "generalConstantMatrixVectorIndexing "
          << DefaultTBuiltInResource.limits.generalConstantMatrixVectorIndexing << "\n";

  return ostream.str();
}

void DecodeResourceLimits(TBuiltInResource* resources, char* config) {
  static const char* delims = " \t\n\r";

  size_t pos = 0;
  std::string configStr(config);

  while ((pos = configStr.find_first_not_of(delims, pos)) != std::string::npos) {
    const size_t token_s = pos;
    const size_t token_e = configStr.find_first_of(delims, token_s);
    const size_t value_s = configStr.find_first_not_of(delims, token_e);
    const size_t value_e = configStr.find_first_of(delims, value_s);
    pos = value_e;

    // Faster to use compare(), but prefering readability.
    const std::string token_str = configStr.substr(token_s, token_e - token_s);
    const std::string value_str = configStr.substr(value_s, value_e - value_s);

    if (value_s == std::string::npos || !(value_str[0] == '-' || isdigit(value_str[0]))) {
      printf("Error: '%s' bad .conf file.  Each name must be followed by one number.\n",
             value_str.c_str());
      return;
    }

    const int value = std::atoi(value_str.c_str());

    if (token_str == "MaxLights") {
      resources->maxLights = value;
    } else if (token_str == "MaxClipPlanes") {
      resources->maxClipPlanes = value;
    } else if (token_str == "MaxTextureUnits") {
      resources->maxTextureUnits = value;
    } else if (token_str == "MaxTextureCoords") {
      resources->maxTextureCoords = value;
    } else if (token_str == "MaxVertexAttribs") {
      resources->maxVertexAttribs = value;
    } else if (token_str == "MaxVertexUniformComponents") {
      resources->maxVertexUniformComponents = value;
    } else if (token_str == "MaxVaryingFloats") {
      resources->maxVaryingFloats = value;
    } else if (token_str == "MaxVertexTextureImageUnits") {
      resources->maxVertexTextureImageUnits = value;
    } else if (token_str == "MaxCombinedTextureImageUnits") {
      resources->maxCombinedTextureImageUnits = value;
    } else if (token_str == "MaxTextureImageUnits") {
      resources->maxTextureImageUnits = value;
    } else if (token_str == "MaxFragmentUniformComponents") {
      resources->maxFragmentUniformComponents = value;
    } else if (token_str == "MaxDrawBuffers") {
      resources->maxDrawBuffers = value;
    } else if (token_str == "MaxVertexUniformVectors") {
      resources->maxVertexUniformVectors = value;
    } else if (token_str == "MaxVaryingVectors") {
      resources->maxVaryingVectors = value;
    } else if (token_str == "MaxFragmentUniformVectors") {
      resources->maxFragmentUniformVectors = value;
    } else if (token_str == "MaxVertexOutputVectors") {
      resources->maxVertexOutputVectors = value;
    } else if (token_str == "MaxFragmentInputVectors") {
      resources->maxFragmentInputVectors = value;
    } else if (token_str == "MinProgramTexelOffset") {
      resources->minProgramTexelOffset = value;
    } else if (token_str == "MaxProgramTexelOffset") {
      resources->maxProgramTexelOffset = value;
    } else if (token_str == "MaxClipDistances") {
      resources->maxClipDistances = value;
    } else if (token_str == "MaxComputeWorkGroupCountX") {
      resources->maxComputeWorkGroupCountX = value;
    } else if (token_str == "MaxComputeWorkGroupCountY") {
      resources->maxComputeWorkGroupCountY = value;
    } else if (token_str == "MaxComputeWorkGroupCountZ") {
      resources->maxComputeWorkGroupCountZ = value;
    } else if (token_str == "MaxComputeWorkGroupSizeX") {
      resources->maxComputeWorkGroupSizeX = value;
    } else if (token_str == "MaxComputeWorkGroupSizeY") {
      resources->maxComputeWorkGroupSizeY = value;
    } else if (token_str == "MaxComputeWorkGroupSizeZ") {
      resources->maxComputeWorkGroupSizeZ = value;
    } else if (token_str == "MaxComputeUniformComponents") {
      resources->maxComputeUniformComponents = value;
    } else if (token_str == "MaxComputeTextureImageUnits") {
      resources->maxComputeTextureImageUnits = value;
    } else if (token_str == "MaxComputeImageUniforms") {
      resources->maxComputeImageUniforms = value;
    } else if (token_str == "MaxComputeAtomicCounters") {
      resources->maxComputeAtomicCounters = value;
    } else if (token_str == "MaxComputeAtomicCounterBuffers") {
      resources->maxComputeAtomicCounterBuffers = value;
    } else if (token_str == "MaxVaryingComponents") {
      resources->maxVaryingComponents = value;
    } else if (token_str == "MaxVertexOutputComponents") {
      resources->maxVertexOutputComponents = value;
    } else if (token_str == "MaxGeometryInputComponents") {
      resources->maxGeometryInputComponents = value;
    } else if (token_str == "MaxGeometryOutputComponents") {
      resources->maxGeometryOutputComponents = value;
    } else if (token_str == "MaxFragmentInputComponents") {
      resources->maxFragmentInputComponents = value;
    } else if (token_str == "MaxImageUnits") {
      resources->maxImageUnits = value;
    } else if (token_str == "MaxCombinedImageUnitsAndFragmentOutputs") {
      resources->maxCombinedImageUnitsAndFragmentOutputs = value;
    } else if (token_str == "MaxCombinedShaderOutputResources") {
      resources->maxCombinedShaderOutputResources = value;
    } else if (token_str == "MaxImageSamples") {
      resources->maxImageSamples = value;
    } else if (token_str == "MaxVertexImageUniforms") {
      resources->maxVertexImageUniforms = value;
    } else if (token_str == "MaxTessControlImageUniforms") {
      resources->maxTessControlImageUniforms = value;
    } else if (token_str == "MaxTessEvaluationImageUniforms") {
      resources->maxTessEvaluationImageUniforms = value;
    } else if (token_str == "MaxGeometryImageUniforms") {
      resources->maxGeometryImageUniforms = value;
    } else if (token_str == "MaxFragmentImageUniforms") {
      resources->maxFragmentImageUniforms = value;
    } else if (token_str == "MaxCombinedImageUniforms") {
      resources->maxCombinedImageUniforms = value;
    } else if (token_str == "MaxGeometryTextureImageUnits") {
      resources->maxGeometryTextureImageUnits = value;
    } else if (token_str == "MaxGeometryOutputVertices") {
      resources->maxGeometryOutputVertices = value;
    } else if (token_str == "MaxGeometryTotalOutputComponents") {
      resources->maxGeometryTotalOutputComponents = value;
    } else if (token_str == "MaxGeometryUniformComponents") {
      resources->maxGeometryUniformComponents = value;
    } else if (token_str == "MaxGeometryVaryingComponents") {
      resources->maxGeometryVaryingComponents = value;
    } else if (token_str == "MaxTessControlInputComponents") {
      resources->maxTessControlInputComponents = value;
    } else if (token_str == "MaxTessControlOutputComponents") {
      resources->maxTessControlOutputComponents = value;
    } else if (token_str == "MaxTessControlTextureImageUnits") {
      resources->maxTessControlTextureImageUnits = value;
    } else if (token_str == "MaxTessControlUniformComponents") {
      resources->maxTessControlUniformComponents = value;
    } else if (token_str == "MaxTessControlTotalOutputComponents") {
      resources->maxTessControlTotalOutputComponents = value;
    } else if (token_str == "MaxTessEvaluationInputComponents") {
      resources->maxTessEvaluationInputComponents = value;
    } else if (token_str == "MaxTessEvaluationOutputComponents") {
      resources->maxTessEvaluationOutputComponents = value;
    } else if (token_str == "MaxTessEvaluationTextureImageUnits") {
      resources->maxTessEvaluationTextureImageUnits = value;
    } else if (token_str == "MaxTessEvaluationUniformComponents") {
      resources->maxTessEvaluationUniformComponents = value;
    } else if (token_str == "MaxTessPatchComponents") {
      resources->maxTessPatchComponents = value;
    } else if (token_str == "MaxPatchVertices") {
      resources->maxPatchVertices = value;
    } else if (token_str == "MaxTessGenLevel") {
      resources->maxTessGenLevel = value;
    } else if (token_str == "MaxViewports") {
      resources->maxViewports = value;
    } else if (token_str == "MaxVertexAtomicCounters") {
      resources->maxVertexAtomicCounters = value;
    } else if (token_str == "MaxTessControlAtomicCounters") {
      resources->maxTessControlAtomicCounters = value;
    } else if (token_str == "MaxTessEvaluationAtomicCounters") {
      resources->maxTessEvaluationAtomicCounters = value;
    } else if (token_str == "MaxGeometryAtomicCounters") {
      resources->maxGeometryAtomicCounters = value;
    } else if (token_str == "MaxFragmentAtomicCounters") {
      resources->maxFragmentAtomicCounters = value;
    } else if (token_str == "MaxCombinedAtomicCounters") {
      resources->maxCombinedAtomicCounters = value;
    } else if (token_str == "MaxAtomicCounterBindings") {
      resources->maxAtomicCounterBindings = value;
    } else if (token_str == "MaxVertexAtomicCounterBuffers") {
      resources->maxVertexAtomicCounterBuffers = value;
    } else if (token_str == "MaxTessControlAtomicCounterBuffers") {
      resources->maxTessControlAtomicCounterBuffers = value;
    } else if (token_str == "MaxTessEvaluationAtomicCounterBuffers") {
      resources->maxTessEvaluationAtomicCounterBuffers = value;
    } else if (token_str == "MaxGeometryAtomicCounterBuffers") {
      resources->maxGeometryAtomicCounterBuffers = value;
    } else if (token_str == "MaxFragmentAtomicCounterBuffers") {
      resources->maxFragmentAtomicCounterBuffers = value;
    } else if (token_str == "MaxCombinedAtomicCounterBuffers") {
      resources->maxCombinedAtomicCounterBuffers = value;
    } else if (token_str == "MaxAtomicCounterBufferSize") {
      resources->maxAtomicCounterBufferSize = value;
    } else if (token_str == "MaxTransformFeedbackBuffers") {
      resources->maxTransformFeedbackBuffers = value;
    } else if (token_str == "MaxTransformFeedbackInterleavedComponents") {
      resources->maxTransformFeedbackInterleavedComponents = value;
    } else if (token_str == "MaxCullDistances") {
      resources->maxCullDistances = value;
    } else if (token_str == "MaxCombinedClipAndCullDistances") {
      resources->maxCombinedClipAndCullDistances = value;
    } else if (token_str == "MaxSamples") {
      resources->maxSamples = value;
#ifdef NV_EXTENSIONS
    } else if (token_str == "MaxMeshOutputVerticesNV") {
      resources->maxMeshOutputVerticesNV = value;
    } else if (token_str == "MaxMeshOutputPrimitivesNV") {
      resources->maxMeshOutputPrimitivesNV = value;
    } else if (token_str == "MaxMeshWorkGroupSizeX_NV") {
      resources->maxMeshWorkGroupSizeX_NV = value;
    } else if (token_str == "MaxMeshWorkGroupSizeY_NV") {
      resources->maxMeshWorkGroupSizeY_NV = value;
    } else if (token_str == "MaxMeshWorkGroupSizeZ_NV") {
      resources->maxMeshWorkGroupSizeZ_NV = value;
    } else if (token_str == "MaxTaskWorkGroupSizeX_NV") {
      resources->maxTaskWorkGroupSizeX_NV = value;
    } else if (token_str == "MaxTaskWorkGroupSizeY_NV") {
      resources->maxTaskWorkGroupSizeY_NV = value;
    } else if (token_str == "MaxTaskWorkGroupSizeZ_NV") {
      resources->maxTaskWorkGroupSizeZ_NV = value;
    } else if (token_str == "MaxMeshViewCountNV") {
      resources->maxMeshViewCountNV = value;
#endif
    } else if (token_str == "nonInductiveForLoops") {
      resources->limits.nonInductiveForLoops = (value != 0);
    } else if (token_str == "whileLoops") {
      resources->limits.whileLoops = (value != 0);
    } else if (token_str == "doWhileLoops") {
      resources->limits.doWhileLoops = (value != 0);
    } else if (token_str == "generalUniformIndexing") {
      resources->limits.generalUniformIndexing = (value != 0);
    } else if (token_str == "generalAttributeMatrixVectorIndexing") {
      resources->limits.generalAttributeMatrixVectorIndexing = (value != 0);
    } else if (token_str == "generalVaryingIndexing") {
      resources->limits.generalVaryingIndexing = (value != 0);
    } else if (token_str == "generalSamplerIndexing") {
      resources->limits.generalSamplerIndexing = (value != 0);
    } else if (token_str == "generalVariableIndexing") {
      resources->limits.generalVariableIndexing = (value != 0);
    } else if (token_str == "generalConstantMatrixVectorIndexing") {
      resources->limits.generalConstantMatrixVectorIndexing = (value != 0);
    } else {
      printf("Warning: unrecognized limit (%s) in configuration file.\n",
             token_str.c_str());
    }
  }
}

// clang-format on
}  // namespace gfx
