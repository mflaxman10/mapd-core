// VERTEX SHADER
#extension GL_ARB_shader_draw_parameters : require

#include <Marks/typeDefines.glsl>
#include <Marks/colorConvertSubroutines.glsl>

// Color conversion stubs
vec4 transformstrokeColorToRGB(in vec4 c) { return c; }
vec4 unpackstrokeColor(in uint c) { return vec4(0); }

// set to 1 to handle accumulation rendering in a geometry shader
#define supportsGeoAccum 1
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
#define usePerVertId <usePerVertId>

#if usePerVertId == 1
#if numid >= 1
in int64_t id;
#endif
#if numid >= 2
in int64_t id1;
#endif
#if numid >= 3
in int64_t id2;
#endif
#endif

in inTx x;
in inTy y;

#define usePerVertColor <usePerVertColor>
#define useUstrokeColor <useUstrokeColor>
#define inTstrokeColor <inTstrokeColorType>
#define inTstrokeColorEnum <inTstrokeColorEnum>
#define outTstrokeColor <outTstrokeColorType>
#define outTstrokeColorEnum <outTstrokeColorEnum>
#if usePerVertColor == 1
in inTstrokeColor strokeColor;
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

#define usePerVertWidth <usePerVertWidth>
#define useUstrokeWidth <useUstrokeWidth>
#define inTstrokeWidth <inTstrokeWidthType>
#define inTstrokeWidthEnum <inTstrokeWidthEnum>
#define outTstrokeWidth <outTstrokeWidthType>
#define outTstrokeWidthEnum <outTstrokeWidthEnum>
#if usePerVertWidth == 1
in inTstrokeWidth strokeWidth;
#endif

#define usePerVertStrokeOpacity <usePerVertStrokeOpacity>
#define useUstrokeOpacity <useUstrokeOpacity>
#define inTstrokeOpacity <inTstrokeOpacityType>
#define inTstrokeOpacityEnum <inTstrokeOpacityEnum>
#define outTstrokeOpacity <outTstrokeOpacityType>
#define outTstrokeOpacityEnum <outTstrokeOpacityEnum>
#if usePerVertStrokeOpacity == 1
in inTstrokeOpacity strokeOpacity;
#endif

#define useUlineJoin <useUlineJoin>

#define inTmiterLimit <inTmiterLimitType>
#define outTmiterLimit <outTmiterLimitType>
#define useUmiterLimit <useUmiterLimit>

#if useSSBO == 1
<lineData>
#endif

// viewport data
struct Viewport
{
  int x;
  int y;
  int width;
  int height;
};

#if IS_OPENGL_DRIVER == 1
layout(std140) uniform LINE_VERT_PUSH_CONSTANTS {
#else // IS_OPENGL_DRIVER
layout(push_constant) uniform LINE_VERT_PUSH_CONSTANTS {
#endif // IS_OPENGL_DRIVER
  uint totalNumItems;
} pushConstants;

layout(<uniformBufferMemoryLayout>, binding = 0) uniform SHARED_VIEWPORT_UBO {
  Viewport viewport;
};

layout(<uniformBufferMemoryLayout>) uniform LINE_VERT_UBO_TYPE {
  mat3x2 uViewProjMatrix;

#if numid > 1
  int id_offsets[numid - 1];
#endif

  uint64_t x_ExpScale;
  uint64_t y_ExpScale;

#if useUstrokeColor == 1
  inTstrokeColor strokeColor;
#endif
  uint64_t strokeColor_ExpScale;

#if useUopacity == 1
  inTopacity opacity;
#endif
  uint64_t opacity_ExpScale;

#if useUstrokeWidth == 1
  inTstrokeWidth strokeWidth;
#endif
  uint64_t strokeWidth_ExpScale;

#if useUstrokeOpacity == 1
  inTstrokeOpacity strokeOpacity;
#endif
  uint64_t strokeOpacity_ExpScale;

#if useUlineJoin == 1
  int lineJoin;
#endif

#if useUmiterLimit == 1
  inTmiterLimit miterLimit;
#endif
  uint64_t miterLimit_ExpScale;

#if useSSBO == 1
  int uSSBOIndexBase;
#endif
};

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

outTstrokeColor getstrokeColor(in inTstrokeColor strokeColor) {
#if (inTstrokeColorEnum == INT || inTstrokeColorEnum == UNSIGNED_INT) && \
    outTstrokeColorEnum == FLOAT_VEC4
  return unpackstrokeColor(strokeColor);
#elif inTstrokeColorEnum == INT64_ARB || inTstrokeColorEnum == UNSIGNED_INT64_ARB
  return unpackstrokeColor(uint(strokeColor));
#else
  return strokeColor;
#endif
}

outTopacity getopacity(in inTopacity opacity) {
#if inTopacityEnum == outTopacityEnum
  return opacity;
#else
  return outTopacity(opacity);
#endif
}

outTstrokeWidth getstrokeWidth(in inTstrokeWidth strokeWidth) {
#if inTstrokeWidthEnum == outTstrokeWidthEnum
  return strokeWidth;
#else
  return outTstrokeWidth(strokeWidth);
#endif
}

outTstrokeOpacity getstrokeOpacity(in inTstrokeOpacity strokeOpacity) {
#if inTstrokeOpacityEnum == outTstrokeOpacityEnum
  return strokeOpacity;
#else
  return outTstrokeOpacity(strokeOpacity);
#endif
}

outTmiterLimit getmiterLimit(in inTmiterLimit miterLimit) {
#if inTmiterLimitEnum == outTmiterLimitEnum
  return miterLimit;
#else
  return outTmiterLimit(miterLimit);
#endif
}

// Projection functions use the viewport data, so they need to be declared after the
// viewport uniform
inTx projectx(in inTx x) {
  return x;
}

inTy projecty(in inTy y) {
  return y;
}

vec2 NDCtoScreen(in float x, in float y) {
  return vec2((x + 1) * (float(viewport.width) / 2.0) + viewport.x,
              (y + 1) * (float(viewport.height) / 2.0) + viewport.y);
}

// TODO(scb): can I merge opacity and stroke opacity?

layout(location = 0) out uint64_t gId;
// location 1 reserved for accumIdx injection
layout(location = 2) out float gOpacity;
layout(location = 3) out vec4 gColor;
layout(location = 4) out float gStrokeWidth;
layout(location = 5) out float gStrokeOpacity;
layout(location = 6) out int gLineJoin;
layout(location = 7) out float gMiterLimit;

void main() {
#if useSSBO == 1
  int iSSBOIndex = gl_DrawIDARB + uSSBOIndexBase;
  gl_Position =
      vec4(NDCtoScreen(
               float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0],
               float(gety(projecty(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1]),
           clamp(float(iSSBOIndex + 1) / float(pushConstants.totalNumItems), 0.0, 1.0),
           1.0);
#else
  gl_Position =
      vec4(NDCtoScreen(
               float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0],
               float(gety(projecty(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1]),
           0.5,
           1.0);
#endif

#if useSSBO == 1 && usePerVertId == 0 && useUid == 0
#if numid >= 1
  gId = lineData[iSSBOIndex].<id> + 1;
#endif
#if numid >= 2
  int total_bitshift = id_offsets[0];
  gId = ((lineData[iSSBOIndex].<id1> + 1) << total_bitshift) | gId;
#endif
#if numid >= 3
  total_bitshift += id_offsets[1];
  gId = ((lineData[iSSBOIndex].<id2> + 1) << total_bitshift) | gId;
#endif
#else
#if numid >= 1
  gId = uint64_t(id + 1);
#endif
#if numid >= 2
  int total_bitshift = id_offsets[0];
  gId = (uint64_t(id1 + 1) << total_bitshift) | gId;
#endif
#if numid >= 3
  total_bitshift += id_offsets[1];
  gId = (uint64_t(id2 + 1) << total_bitshift) | gId;
#endif
#endif

#if useSSBO == 1 && usePerVertColor == 0 && useUstrokeColor == 0
  gColor = transformstrokeColorToRGB(getstrokeColor(lineData[iSSBOIndex].<strokeColor>));
#else
  gColor = transformstrokeColorToRGB(getstrokeColor(strokeColor));
#endif

#if useSSBO == 1 && usePerVertOpacity == 0 && useUopacity == 0
  gOpacity = float(getopacity(lineData[iSSBOIndex].<opacity>));
#else
  gOpacity = float(getopacity(opacity));
#endif

#if useSSBO == 1 && usePerVertWidth == 0 && useUstrokeWidth == 0
  gStrokeWidth = float(getstrokeWidth(lineData[iSSBOIndex].<strokeWidth>));
#else
  gStrokeWidth = float(getstrokeWidth(strokeWidth));
#endif

#if useSSBO == 1 && usePerVertStrokeOpacity == 0 && useUstrokeOpacity == 0
  gStrokeOpacity = float(getstrokeOpacity(lineData[iSSBOIndex].<strokeOpacity>));
#else
  gStrokeOpacity = float(getstrokeOpacity(strokeOpacity));
#endif

#if useSSBO == 1 && useUlineJoin == 0
  gLineJoin = lineData[iSSBOIndex].<lineJoin>;
#else
  gLineJoin = lineJoin;
#endif
#if useSSBO == 1 && useUmiterLimit == 0
  gMiterLimit = float(getmiterLimit(lineData[iSSBOIndex].<miterLimit>));
#else
  gMiterLimit = float(getmiterLimit(miterLimit));
#endif
}
