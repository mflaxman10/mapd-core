// VERTEX SHADER

#include <Marks/typeDefines.glsl>
#include <Utils/colorConvertSubroutines.glsl>
#include <Marks/coordConvertSubroutines.glsl>

#define IS_MULTISAMPLING <isMultiSampling>

out <VertexOutputs>;

// Color conversion declarations
vec4 transformfillColorToRGB(in vec4 c) { return c; }
vec4 unpackfillColor(in uint c) { return vec4(0); }

// Properties
#define inTx <inTxType>
#define inTxEnum <inTxEnum>
#define outTx <outTxType>
#define outTxEnum <outTxEnum>

#define inTy <inTyType>
#define inTyEnum <inTyEnum>
#define outTy <outTyType>
#define outTyEnum <outTyEnum>

#define inTsize <inTsizeType>
#define inTsizeEnum <inTsizeEnum>
#define outTsize <outTsizeType>
#define outTsizeEnum <outTsizeEnum>

#define inTopacity <inTopacityType>
#define inTopacityEnum <inTopacityEnum>
#define outTopacity <outTopacityType>
#define outTopacityEnum <outTopacityEnum>

#define inTfillColor <inTfillColorType>
#define inTfillColorEnum <inTfillColorEnum>
#define outTfillColor <outTfillColorType>
#define outTfillColorEnum <outTfillColorEnum>

#define inTfillOpacity <inTfillOpacityType>
#define inTfillOpacityEnum <inTfillOpacityEnum>
#define outTfillOpacity <outTfillOpacityType>
#define outTfillOpacityEnum <outTfillOpacityEnum>

#define numid <numid>

#define useKey <useKey>

<VertexProperties>

// viewport data
struct Viewport {
  int x;
  int y;
  int width;
  int height;
};

layout(std430, binding = 0) uniform SHARED_VIEWPORT_UBO {
  Viewport viewport;
};

layout(std430) uniform <UniformProperties>;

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

outTfillColor getfillColor(in inTfillColor fillColor) {
#if (inTfillColorEnum == INT || inTfillColorEnum == UNSIGNED_INT) && \
    outTfillColorEnum == FLOAT_VEC4
  return unpackfillColor(fillColor);
#elif inTfillColorEnum == INT64_ARB || inTfillColorEnum == UNSIGNED_INT64_ARB
  return unpackfillColor(uint(fillColor));
#else
  return fillColor;
#endif
}

////////////////////////////////////////////////////////////////
// Grow primitive slightly to avoid multi-sampling issues at the edges
// This is compensated in the fragment shader which shrinks the circle diameter
// by 2 pixels
const float kMultiSamplingSizePad = 2.0;

void main() {
#if useKey == 1
  if (key == invalidKey) {
    gl_Position = vec4(-10, -10, -10, 0);
    fPointSize = 0.0;
    gl_PointSize = 0.0;
    fColor = vec4(0, 0, 0, 0);
    fRowId = 0;
  } else
#endif // useKey == 1
  {
    gl_Position =
        vec4(float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0],
             float(gety(projecty(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1],
             0.5,
             1.0);
#if IS_MULTISAMPLING == 1
    float sz = float(getsize(size)) + kMultiSamplingSizePad;
#else
    float sz = float(getsize(size));
#endif
    fPointSize = sz;
    gl_PointSize = sz;

    fColor = transformfillColorToRGB(getfillColor(fillColor));
    fColor.a *= float(getopacity(opacity)) * float(getfillOpacity(fillOpacity));

  // ids from queries go from 0 to numrows-1, but since we're storing
  // the ids as unsigned ints, and there isn't a way to specify the
  // clear value for secondary buffers, we need to account for that
  // offset here
#if numid >= 1
    fRowId = uint64_t(id + 1);
#endif
#if numid >= 2
    int total_bitshift = id_offsets[0];
    fRowId = (uint64_t(id1 + 1) << total_bitshift) | fRowId;
#endif
#if numid >= 3
    total_bitshift += id_offsets[1];
    fRowId = (uint64_t(id2 + 1) << total_bitshift) | fRowId;
#endif
  }
}
