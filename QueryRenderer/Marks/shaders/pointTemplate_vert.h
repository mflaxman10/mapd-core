#ifndef POINTTEMPLATE_VERT_H_
#define POINTTEMPLATE_VERT_H_

#include <string>

namespace QueryRenderer {
struct PointTemplate_Vert {
  static const std::string source;
};

const std::string PointTemplate_Vert::source = R"glsl(
// VERTEX SHADER

#version 450 core

#define useUx <useUx>
#define inTx <inTxType>
#define inTxEnum <inTxEnum>
#define outTx <outTxType>
#define outTxEnum <outTxEnum>

#define useUy <useUy>
#define inTy <inTyType>
#define inTyEnum <inTyEnum>
#define outTy <outTyType>
#define outTyEnum <outTyEnum>

// #define useUz <useUz>
// #define inTz float
// #define outTz float

#define useUsize <useUsize>
#define inTsize <inTsizeType>
#define inTsizeEnum <inTsizeEnum>
#define outTsize <outTsizeType>
#define outTsizeEnum <outTsizeEnum>

#define useUopacity <useUopacity>
#define inTopacity <inTopacityType>
#define inTopacityEnum <inTopacityEnum>
#define outTopacity <outTopacityType>
#define outTopacityEnum <outTopacityEnum>

#define useUfillColor <useUfillColor>
#define inTfillColor <inTfillColorType>
#define inTfillColorEnum <inTfillColorEnum>
#define outTfillColor <outTfillColorType>
#define outTfillColorEnum <outTfillColorEnum>

#define useUfillOpacity <useUfillOpacity>
#define inTfillOpacity <inTfillOpacityType>
#define inTfillOpacityEnum <inTfillOpacityEnum>
#define outTfillOpacity <outTfillOpacityType>
#define outTfillOpacityEnum <outTfillOpacityEnum>

#define useUid <useUid>
#define inTid <inTidType>
#define inTidEnum <inTidEnum>

#define useKey <useKey>
#define useUkey <useUkey>
#define inTkey <inTkeyType>

#if EXT_GL_NV_gpu_shader5 == 1 || EXT_GL_AMD_gpu_shader_int64 == 1 || EXT_GL_ARB_gpu_shader5 == 1 
#define EXP_TYPE uint64_t
#else
#define EXP_TYPE uint
#endif

uniform mat3x2 uViewProjMatrix;

#if useUx == 1
uniform inTx x;
#else
in inTx x;
#endif
uniform EXP_TYPE x_ExpScale;

#if useUy == 1
uniform inTy y;
#else
in inTy y;
#endif
uniform EXP_TYPE y_ExpScale;

// #if useUz == 1
// uniform inTz z;
// #else
// in inTz z;
// #endif
// uniform EXP_TYPE z_ExpScale;

#if useUsize == 1
uniform inTsize size;
#else
in inTsize size;
#endif
uniform EXP_TYPE size_ExpScale;

#if useUopacity == 1
uniform inTopacity opacity;
#else
in inTopacity opacity;
#endif
uniform EXP_TYPE opacity_ExpScale;

#if useUfillColor == 1
uniform inTfillColor fillColor;
#else
in inTfillColor fillColor;
#endif
uniform EXP_TYPE fillColor_ExpScale;

#if useUfillOpacity == 1
uniform inTfillOpacity fillOpacity;
#else
in inTfillOpacity fillOpacity;
#endif
uniform EXP_TYPE fillOpacity_ExpScale;

#if useUid == 1
uniform inTid id;
#else
in inTid id;
#endif

#if useKey == 1
#if useUkey == 1
uniform inTkey key;
#else
in inTkey key;
#endif
uniform inTkey invalidKey;
#endif

// TODO(croot): create general conversion utilities somewhere
// that can be added via #include
double convertDecimalToDouble(in int64_t val, in EXP_TYPE scale) {
  return double(val) / double(scale);
}

// viewport data
struct Viewport
{
    int x;
    int y;
    int width;
    int height;
};
uniform Viewport viewport;

inTx projectx(in inTx x) {
  return x;
}

inTy projecty(in inTy y) {
  return y;
}

outTx getx(in inTx x) {
#if inTxEnum == outTxEnum
  return x;
#else
  return outTx(x);
#endif
}

outTy gety(in inTy y) {
#if inTyEnum == outTyEnum
  return y;
#else
  return outTy(y);
#endif
}

// outTz getz(in inTz z) {
//     return z;
// }

outTsize getsize(in inTsize size) {
#if inTsizeEnum == outTsizeEnum
  return size;
#else
  return outTsize(size);
#endif
}

outTopacity getopacity(in inTopacity opacity) {
#if inTopacityEnum == outTopacityEnum
  return opacity;
#else
  return outTopacity(opacity);
#endif
}

outTfillOpacity getfillOpacity(in inTfillOpacity fillOpacity) {
#if inTfillOpacityEnum == outTfillOpacityEnum
  return fillOpacity;
#else
  return outTfillOpacity(fillOpacity);
#endif
}

<colorConvertSubroutines>
subroutine uniform TransformColorToRGBSubroutine transformfillColorToRGB;
subroutine uniform UnpackColorSubroutine unpackfillColor;
    
outTfillColor getfillColor(in inTfillColor fillColor) {
#if (inTfillColorEnum == INT || inTfillColorEnum == UNSIGNED_INT) && outTfillColorEnum == FLOAT_VEC4
  return unpackfillColor(fillColor);
#elif inTfillColorEnum == INT64_NV || inTfillColorEnum == UNSIGNED_INT64_NV
  return unpackfillColor(uint(fillColor));
#else
  return fillColor;
#endif
}

////////////////////////////////////////////////////////////////
/**
* Non-interpolated shader outputs.
*/
flat out inTid fPrimitiveId;  // the id of the primitive
flat out vec4 fColor;        // the output color of the primitive
flat out float fPointSize;   // the point size of the vertex

void main() {
#if useKey == 1
  if (key != invalidKey) {
    gl_Position = vec4(float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0], float(gety(projecty(y))) *
    uViewProjMatrix[1][1] + uViewProjMatrix[2][1], 0.5, 1.0);
    float sz = float(getsize(size));
    fPointSize = sz;
    gl_PointSize = sz;

    fColor = transformfillColorToRGB(getfillColor(fillColor));
  } else {
    gl_Position = vec4(-10, -10, -10, 0);
    fPointSize = 0.0;
    gl_PointSize = 0.0;
    fColor = vec4(0, 0, 0, 0);
  }
#else
  gl_Position = vec4(float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0], float(gety(projecty(y))) *
  uViewProjMatrix[1][1] + uViewProjMatrix[2][1], 0.5, 1.0);
  float sz = float(getsize(size));
  fPointSize = sz;
  gl_PointSize = sz;

  fColor = transformfillColorToRGB(getfillColor(fillColor));
#endif

  fColor.a *= float(getopacity(opacity)) * float(getfillOpacity(fillOpacity));

// ids from queries go from 0 to numrows-1, but since we're storing
// the ids as unsigned ints, and there isn't a way to specify the
// clear value for secondary buffers, we need to account for that
// offset here
  fPrimitiveId = id + 1;
}

)glsl";

}  // namespace QueryRenderer

#endif  // POINTTEMPLATE_VERT_H_
