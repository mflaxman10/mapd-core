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

#define numid <numid>
#if numid > 0
#define inTid <inTidType>
#define inTidEnum <inTidEnum>
#else
#define inTid int
#endif

#define useKey <useKey>
#define useUkey <useUkey>
#define inTkey <inTkeyType>

#if EXT_GL_NV_gpu_shader5 == 1 || EXT_GL_AMD_gpu_shader_int64 == 1 || \
    EXT_GL_ARB_gpu_shader5 == 1
#define EXP_TYPE uint64_t
#else
#define EXP_TYPE uint
#endif

#if useUx == 0
in inTx x;
#endif

#if useUy == 0
in inTy y;
#endif

#if useUsize == 0
in inTsize size;
#endif

#if useUopacity == 0
in inTopacity opacity;
#endif

#if useUfillColor == 0
in inTfillColor fillColor;
#endif

#if useUfillOpacity == 0
in inTfillOpacity fillOpacity;
#endif

#if numid >= 1
in inTid id;
#endif
#if numid >= 2
in inTid id1;
#endif
#if numid >= 3
in inTid id2;
#endif

#if useKey == 1
#if useUkey == 0
in inTkey key;
#endif
#endif

// viewport data
struct Viewport {
  int x;
  int y;
  int width;
  int height;
};

layout(std140) uniform POINT_VERT_UBO_TYPE_<uniqueUboSuffix> {
  mat3x2 uViewProjMatrix;

#if useUx == 1
  inTx x;
#endif
  EXP_TYPE x_ExpScale;

#if useUy == 1
  inTy y;
#endif
  EXP_TYPE y_ExpScale;

#if useUsize == 1
  inTsize size;
#endif
  EXP_TYPE size_ExpScale;

#if useUopacity == 1
  inTopacity opacity;
#endif
  EXP_TYPE opacity_ExpScale;

#if useUfillColor == 1
  inTfillColor fillColor;
#endif
  EXP_TYPE fillColor_ExpScale;

#if useUfillOpacity == 1
  inTfillOpacity fillOpacity;
#endif
  EXP_TYPE fillOpacity_ExpScale;

#if numid > 1
  int id_offsets[numid - 1];
#endif

#if useKey == 1
#if useUkey == 1
  inTkey key;
#endif
  inTkey invalidKey;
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

<colorConvertSubroutines> subroutine uniform TransformColorToRGBSubroutine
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

////////////////////////////////////////////////////////////////
/**
 * Non-interpolated shader outputs.
 */
flat out inTid fPrimitiveId;  // the id of the primitive
flat out vec4 fColor;         // the output color of the primitive
flat out float fPointSize;    // the point size of the vertex

void main() {
#if useKey == 1
  if (key != invalidKey) {
    gl_Position =
        vec4(float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0],
             float(gety(projecty(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1],
             0.5,
             1.0);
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
  gl_Position =
      vec4(float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0],
           float(gety(projecty(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1],
           0.5,
           1.0);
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
#if numid >= 1
  fPrimitiveId = id + 1;
#endif
#if numid >= 2
  int total_bitshift = id_offsets[0];
  fPrimitiveId = ((id1 + 1) << total_bitshift) | fPrimitiveId;
#endif
#if numid >= 3
  total_bitshift += id_offsets[1];
  fPrimitiveId = ((id2 + 1) << total_bitshift) | fPrimitiveId;
#endif
}
