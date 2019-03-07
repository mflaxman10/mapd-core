// VERTEX SHADER

#version 450 core
#extension GL_ARB_shader_draw_parameters : require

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
#if numid > 0
#define inTid <inTidType>
#define inTidEnum <inTidEnum>
#else
#define inTid int
#endif
#define usePerVertId <usePerVertId>

#if EXT_GL_NV_gpu_shader5 == 1 || EXT_GL_AMD_gpu_shader_int64 == 1 || \
    EXT_GL_ARB_gpu_shader5 == 1
#define EXP_TYPE uint64_t
#else
#define EXP_TYPE uint
#endif

#if usePerVertId == 1 || useSSBO == 0
#if numid >= 1
in inTid id;
#endif
#if numid >= 2
in inTid id1;
#endif
#if numid >= 3
in inTid id2;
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
#if usePerVertColor == 1 || useSSBO == 0
in inTstrokeColor strokeColor;
#endif

#define usePerVertOpacity <usePerVertOpacity>
#define useUopacity <useUopacity>
#define inTopacity <inTopacityType>
#define inTopacityEnum <inTopacityEnum>
#define outTopacity <outTopacityType>
#define outTopacityEnum <outTopacityEnum>
#if usePerVertOpacity == 1 || useSSBO == 0
in inTopacity opacity;
#endif

#define usePerVertWidth <usePerVertWidth>
#define useUstrokeWidth <useUstrokeWidth>
#define inTstrokeWidth <inTstrokeWidthType>
#define inTstrokeWidthEnum <inTstrokeWidthEnum>
#define outTstrokeWidth <outTstrokeWidthType>
#define outTstrokeWidthEnum <outTstrokeWidthEnum>
#if usePerVertWidth == 1 || useSSBO == 0
in inTstrokeWidth strokeWidth;
#endif

#define usePerVertStrokeOpacity <usePerVertStrokeOpacity>
#define useUstrokeOpacity <useUstrokeOpacity>
#define inTstrokeOpacity <inTstrokeOpacityType>
#define inTstrokeOpacityEnum <inTstrokeOpacityEnum>
#define outTstrokeOpacity <outTstrokeOpacityType>
#define outTstrokeOpacityEnum <outTstrokeOpacityEnum>
#if usePerVertStrokeOpacity == 1 || useSSBO == 0
in inTstrokeOpacity strokeOpacity;
#endif

#define useUlineJoin <useUlineJoin>
#if useSSBO == 0
in int lineJoin;
#endif

#define inTmiterLimit <inTmiterLimitType>
#define outTmiterLimit <outTmiterLimitType>
#define useUmiterLimit <useUmiterLimit>
#if useSSBO == 0
in inTmiterLimit miterLimit;
#endif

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

layout(std140) uniform LINE_VERT_UBO_TYPE_<uniqueUboSuffix> {
  mat3x2 uViewProjMatrix;
  uint totalNumItems;

#if numid > 1
  int id_offsets[numid - 1];
#endif

  EXP_TYPE x_ExpScale;
  EXP_TYPE y_ExpScale;

#if useUstrokeColor == 1
  inTstrokeColor strokeColor;
#endif
  EXP_TYPE strokeColor_ExpScale;

#if useUopacity == 1
  inTopacity opacity;
#endif
  EXP_TYPE opacity_ExpScale;

#if useUstrokeWidth == 1
  inTstrokeWidth strokeWidth;
#endif
  EXP_TYPE strokeWidth_ExpScale;

#if useUstrokeOpacity == 1
  inTstrokeOpacity strokeOpacity;
#endif
  EXP_TYPE strokeOpacity_ExpScale;

#if useUlineJoin == 1
  int lineJoin;
#endif

#if useUmiterLimit == 1
  inTmiterLimit miterLimit;
#endif
  EXP_TYPE miterLimit_ExpScale;

#if useSSBO == 1
  int uSSBOIndexBase;
#endif

  Viewport viewport;
};

// TODO(croot): create general conversion utilities somewhere
// that can be added via #include
#define NULL_DECIMAL (int64_t(1) << 63)
double convertDecimalToDouble(in int64_t val, in EXP_TYPE scale) {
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

<colorConvertSubroutines>
subroutine uniform TransformColorToRGBSubroutine
    transformstrokeColorToRGB;
subroutine uniform UnpackColorSubroutine unpackstrokeColor;

outTstrokeColor getstrokeColor(in inTstrokeColor strokeColor) {
#if (inTstrokeColorEnum == INT || inTstrokeColorEnum == UNSIGNED_INT) && \
    outTstrokeColorEnum == FLOAT_VEC4
  return unpackstrokeColor(strokeColor);
#elif inTstrokeColorEnum == INT64_NV || inTstrokeColorEnum == UNSIGNED_INT64_NV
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

out inTid gId;
out float gOpacity;
out vec4 gColor;
out float gStrokeWidth;
out float gStrokeOpacity;
out int gLineJoin;
out float gMiterLimit;

void main() {
#if useSSBO == 1
  int iSSBOIndex = gl_DrawIDARB + uSSBOIndexBase;
  gl_Position =
      vec4(NDCtoScreen(
               float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0],
               float(gety(projecty(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1]),
           max(-1.0, min(2.0 * float(iSSBOIndex / float(totalNumItems)) - 1.0, 1.0)),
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
  gId = id + 1;
#endif
#if numid >= 2
  int total_bitshift = id_offsets[0];
  gId = ((id1 + 1) << total_bitshift) | gId;
#endif
#if numid >= 3
  total_bitshift += id_offsets[1];
  gId = ((id2 + 1) << total_bitshift) | gId;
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
  if (gLineJoin == 2) {
#if useSSBO == 1 && useUmiterLimit == 0
    gMiterLimit = float(getmiterLimit(lineData[iSSBOIndex].<miterLimit>));
#else
    gMiterLimit = float(getmiterLimit(miterLimit));
#endif
  }
}
