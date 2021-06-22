// VERTEX SHADER
#extension GL_ARB_shader_draw_parameters : require

#include <Marks/typeDefines.glsl>
#include <Marks/colorConvertSubroutines.glsl>

// Color conversion stubs
vec4 transformfillColorToRGB(in vec4 c) { return c; }
vec4 unpackfillColor(in uint c) { return vec4(0); }

#define useSSBO <useSSBO>

#define inTx <inTxType>
#define inTxEnum <inTxEnum>
#define outTx <outTxType>
#define outTxEnum <outTxEnum>

#define inTy <inTyType>
#define inTyEnum <inTyEnum>
#define outTy <outTyType>
#define outTyEnum <outTyEnum>

#define numid <numid>

in inTx x;
in inTy y;

#define usePerVertColor <usePerVertColor>
#define useUfillColor <useUfillColor>
#define inTfillColor <inTfillColorType>
#define inTfillColorEnum <inTfillColorEnum>
#define outTfillColor <outTfillColorType>
#define outTfillColorEnum <outTfillColorEnum>
#if usePerVertColor == 1
in inTfillColor fillColor;
#endif

#define usePerVertOpacity <usePerVertOpacity>
#define useUopacity <useUopacity>
#define inTopacity <inTopacityType>
#define inTopacityEnum <inTopacityEnum>
#define outTopacity <outTopacityType>
#define outTopacityEnum <outTopacityEnum>
#if usePerVertOpacity == 1
in inTopacity opacity;
#endif

#define usePerVertFillOpacity <usePerVertFillOpacity>
#define useUfillOpacity <useUfillOpacity>
#define inTfillOpacity <inTfillOpacityType>
#define inTfillOpacityEnum <inTfillOpacityEnum>
#define outTfillOpacity <outTfillOpacityType>
#define outTfillOpacityEnum <outTfillOpacityEnum>
#if usePerVertFillOpacity == 1
in inTfillOpacity fillOpacity;
#endif

#if useSSBO == 1
<polyData>
#endif

// TODO(croot): create general conversion utilities somewhere
// that can be added via #include
#define NULL_DECIMAL (int64_t(1) << 63)
    double convertDecimalToDouble(in int64_t val, in uint64_t scale) {
  double rtn = double(val);
  if (val != NULL_DECIMAL) {
    rtn /= double(scale);
  }
  return rtn;
}

// viewport data
struct Viewport {
  int x;
  int y;
  int width;
  int height;
};

layout(<uniformBufferMemoryLayout>, binding = 0) uniform SHARED_VIEWPORT_UBO {
  Viewport viewport;
};

layout(<uniformBufferMemoryLayout>) uniform POLY_VERT_UBO_TYPE {
  uint totalNumPolys;
  mat3x2 uViewProjMatrix;

  uint64_t x_ExpScale;
  uint64_t y_ExpScale;

#if numid > 1
  int id_offsets[numid - 1];
#endif

#if useUfillColor == 1
  inTfillColor fillColor;
#endif
  uint64_t fillColor_ExpScale;

#if useUopacity == 1
  inTopacity opacity;
#endif
  uint64_t opacity_ExpScale;

#if useUfillOpacity == 1
  inTfillOpacity fillOpacity;
#endif
  uint64_t fillOpacity_ExpScale;
};

#if useSSBO == 1
#if IS_OPENGL_DRIVER == 1
layout(std140) uniform POLY_VERT_PUSH_CONSTANTS {
#else // IS_OPENGL_DRIVER
layout(push_constant) uniform POLY_VERT_PUSH_CONSTANTS {
#endif // IS_OPENGL_DRIVER
  int uSSBOIndexBase;
} pushConstants;
#endif // useSSBO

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

////////////////////////////////////////////////////////////////
/**
 * Non-interpolated shader outputs.
 */
layout(location = 0) flat out uint64_t fPrimitiveId;  // the id of the primitive

// the output color of the primitive
#if usePerVertColor == 1
layout(location = 1) out vec4 fColor;
#else
layout(location = 1) flat out vec4 fColor;
#endif

#if usePerVertOpacity == 1
layout(location = 2) out float fOpacity;
#else
layout(location = 2) flat out float fOpacity;
#endif

#if usePerVertFillOpacity == 1
layout(location = 3) out float fFillOpacity;
#else
layout(location = 3) flat out float fFillOpacity;
#endif

void main() {
#if useSSBO == 1
  int iSSBOIndex = gl_DrawIDARB + pushConstants.uSSBOIndexBase;
  gl_Position =
      vec4(float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0],
           float(gety(projecty(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1],
           clamp(float(iSSBOIndex + 1) / float(totalNumPolys), 0.0, 1.0),
           1.0);
#else
  gl_Position =
      vec4(float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0],
           float(gety(projecty(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1],
           0.5,
           1.0);
#endif

#if usePerVertColor == 1 || useUfillColor == 1
  fColor = transformfillColorToRGB(getfillColor(fillColor));
#elif useSSBO == 1
  fColor = transformfillColorToRGB(getfillColor(polyData[iSSBOIndex].<fillColor>));
#endif

#if useSSBO == 1 && usePerVertOpacity == 0 && useUopacity == 0
  fOpacity = float(getopacity(polyData[iSSBOIndex].<opacity>));
#else
  fOpacity = float(getopacity(opacity));
#endif

#if useSSBO == 1 && usePerVertFillOpacity == 0 && useUfillOpacity == 0
  fFillOpacity = float(getfillOpacity(polyData[iSSBOIndex].<fillOpacity>));
#else
  fFillOpacity = float(getfillOpacity(fillOpacity));
#endif

  // if fully transparent, "discard" polygon (push to far clip plane)
  float fFinalOpacity = fOpacity * fFillOpacity * fColor.a;
  if (fFinalOpacity <= 0.0) {
    gl_Position.z = -1.0;
  }

  // ids from queries go from 0 to numrows-1, but since we're storing
  // the ids as unsigned ints, and there isn't a way to specify the
  // clear value for secondary buffers, we need to account for that
  // offset here
#if useSSBO == 1
#if numid >= 1
  fPrimitiveId = polyData[iSSBOIndex].<id> + 1;
#endif
#if numid >= 2
  int total_bitshift = id_offsets[0];
  fPrimitiveId = ((polyData[iSSBOIndex].<id1> + 1) << total_bitshift) | fPrimitiveId;
#endif
#if numid >= 3
  total_bitshift += id_offsets[1];
  fPrimitiveId = ((polyData[iSSBOIndex].<id2> + 1) << total_bitshift) | fPrimitiveId;
#endif
#endif
}
