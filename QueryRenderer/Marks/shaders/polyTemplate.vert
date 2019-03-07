// VERTEX SHADER

#version 450 core
#extension GL_ARB_shader_draw_parameters : require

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

#if EXT_GL_NV_gpu_shader5 == 1 || EXT_GL_AMD_gpu_shader_int64 == 1 || \
    EXT_GL_ARB_gpu_shader5 == 1
#define EXP_TYPE uint64_t
#else
#define EXP_TYPE uint
#endif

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
#if usePerVertOpacity == 1 || useSSBO == 0
in inTopacity opacity;
#endif

#define usePerVertFillOpacity <usePerVertFillOpacity>
#define useUfillOpacity <useUfillOpacity>
#define inTfillOpacity <inTfillOpacityType>
#define inTfillOpacityEnum <inTfillOpacityEnum>
#define outTfillOpacity <outTfillOpacityType>
#define outTfillOpacityEnum <outTfillOpacityEnum>
#if usePerVertOpacity == 1 || useSSBO == 0
in inTfillOpacity fillOpacity;
#endif

#if useSSBO == 1
<polyData>
#endif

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

// viewport data
struct Viewport {
  int x;
  int y;
  int width;
  int height;
};

layout(std140) uniform POLY_VERT_UBO_TYPE_<uniqueUboSuffix> {
  uint totalNumPolys;
  mat3x2 uViewProjMatrix;

  EXP_TYPE x_ExpScale;
  EXP_TYPE y_ExpScale;

#if numid > 1
  int id_offsets[numid - 1];
#endif

#if useUfillColor == 1
  inTfillColor fillColor;
#endif
  EXP_TYPE fillColor_ExpScale;

#if useUopacity == 1
  inTopacity opacity;
#endif
  EXP_TYPE opacity_ExpScale;

#if useUfillOpacity == 1
  inTfillOpacity fillOpacity;
#endif
  EXP_TYPE fillOpacity_ExpScale;

#if useSSBO == 1
  int uSSBOIndexBase;
#endif

  Viewport viewport;
};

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

<colorConvertSubroutines>
subroutine uniform TransformColorToRGBSubroutine
    transformfillColorToRGB;
subroutine uniform UnpackColorSubroutine unpackfillColor;

outTfillColor getfillColor(in inTfillColor fillColor) {
#if (inTfillColorEnum == INT || inTfillColorEnum == UNSIGNED_INT) && \
    outTfillColorEnum == FLOAT_VEC4
  return unpackfillColor(fillColor);
#elif inTfillColorEnum == INT64_NV || inTfillColorEnum == UNSIGNED_INT64_NV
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
flat out inTid fPrimitiveId;  // the id of the primitive

// the output color of the primitive
#if usePerVertColor == 1
out vec4 fColor;
#else
flat out vec4 fColor;
#endif

#if usePerVertOpacity == 1
out float fOpacity;
#else
flat out float fOpacity;
#endif

#if usePerVertFillOpacity == 1
out float fFillOpacity;
#else
flat out float fFillOpacity;
#endif

void main() {
#if useSSBO == 1
  int iSSBOIndex = gl_DrawIDARB + uSSBOIndexBase;
  gl_Position =
      vec4(float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0],
           float(gety(projecty(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1],
           max(-1.0, min(2.0 * float(iSSBOIndex) / float(totalNumPolys) - 1.0, 1.0)),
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
