// VERTEX SHADER
#include <Marks/typeDefines.glsl>
#include <Marks/colorConvertSubroutines.glsl>

#include <Marks/fastSymbolDefines.glsl>

// Color conversion stubs
vec4 transformfillColorToRGB(in vec4 c) { return c; }
vec4 transformstrokeColorToRGB(in vec4 c) { return c; }
vec4 unpackfillColor(in uint c) { return vec4(0); }
vec4 unpackstrokeColor(in uint c) { return vec4(0); }

// Input RenderProperties
#define useUshape <useUshape>
#define inTshape <inTshapeType>
#define inTshapeEnum <inTshapeEnum>
#define outTshape <outTshapeType>
#define outTshapeEnum <outTshapeEnum>

#define useUx <useUx>
#define inTx <inTxType>
#define inTxEnum <inTxEnum>
#define outTx <outTxType>
#define outTxEnum <outTxEnum>

#define useUx2 <useUx2>
#define inTx2 <inTx2Type>
#define inTx2Enum <inTx2Enum>
#define outTx2 <outTx2Type>
#define outTx2Enum <outTx2Enum>

#define useUxc <useUxc>
#define inTxc <inTxcType>
#define inTxcEnum <inTxcEnum>
#define outTxc <outTxcType>
#define outTxcEnum <outTxcEnum>

#define useUy <useUy>
#define inTy <inTyType>
#define inTyEnum <inTyEnum>
#define outTy <outTyType>
#define outTyEnum <outTyEnum>

#define useUy2 <useUy2>
#define inTy2 <inTy2Type>
#define inTy2Enum <inTy2Enum>
#define outTy2 <outTy2Type>
#define outTy2Enum <outTy2Enum>

#define useUyc <useUyc>
#define inTyc <inTycType>
#define inTycEnum <inTycEnum>
#define outTyc <outTycType>
#define outTycEnum <outTycEnum>

#define useUwidth <useUwidth>
#define inTwidth <inTwidthType>
#define inTwidthEnum <inTwidthEnum>
#define outTwidth <outTwidthType>
#define outTwidthEnum <outTwidthEnum>

#define useUheight <useUheight>
#define inTheight <inTheightType>
#define inTheightEnum <inTheightEnum>
#define outTheight <outTheightType>
#define outTheightEnum <outTheightEnum>

#define useUopacity <useUopacity>
#define inTopacity <inTopacityType>
#define inTopacityEnum <inTopacityEnum>
#define outTopacity <outTopacityType>
#define outTopacityEnum <outTopacityEnum>

#define numid <numid>

#define useKey <useKey>
#define useUkey <useUkey>

#define doHeatmapEdgePad <doHeatmapEdgePad>

#if useUshape == 0
in inTshape shape;
#endif

#if useUx == 0
in inTx x;
#endif

#if useUx2 == 0
in inTx2 x2;
#endif

#if useUxc == 0
in inTxc xc;
#endif

#if useUy == 0
in inTy y;
#endif

#if useUy2 == 0
in inTy2 y2;
#endif

#if useUyc == 0
in inTyc yc;
#endif

#if useUwidth == 0
in inTwidth width;
#endif

#if useUheight == 0
in inTheight height;
#endif

#if useUopacity == 0
in inTopacity opacity;
#endif

#define useUfillColor <useUfillColor>
#define inTfillColor <inTfillColorType>
#define inTfillColorEnum <inTfillColorEnum>
#define outTfillColor <outTfillColorType>
#define outTfillColorEnum <outTfillColorEnum>
#if useUfillColor == 0
in inTfillColor fillColor;
#endif

#define useUfillOpacity <useUfillOpacity>
#define inTfillOpacity <inTfillOpacityType>
#define inTfillOpacityEnum <inTfillOpacityEnum>
#define outTfillOpacity <outTfillOpacityType>
#define outTfillOpacityEnum <outTfillOpacityEnum>

#if useUfillOpacity == 0
in inTfillOpacity fillOpacity;
#endif

#define useUstrokeColor <useUstrokeColor>
#define inTstrokeColor <inTstrokeColorType>
#define inTstrokeColorEnum <inTstrokeColorEnum>
#define outTstrokeColor <outTstrokeColorType>
#define outTstrokeColorEnum <outTstrokeColorEnum>
#if useUstrokeColor == 0
in inTstrokeColor strokeColor;
#endif

#define useUstrokeWidth <useUstrokeWidth>
#define inTstrokeWidth <inTstrokeWidthType>
#define inTstrokeWidthEnum <inTstrokeWidthEnum>
#define outTstrokeWidth <outTstrokeWidthType>
#define outTstrokeWidthEnum <outTstrokeWidthEnum>
#if useUstrokeWidth == 0
in inTstrokeWidth strokeWidth;
#endif

#define useUstrokeOpacity <useUstrokeOpacity>
#define inTstrokeOpacity <inTstrokeOpacityType>
#define inTstrokeOpacityEnum <inTstrokeOpacityEnum>
#define outTstrokeOpacity <outTstrokeOpacityType>
#define outTstrokeOpacityEnum <outTstrokeOpacityEnum>

#if useUstrokeOpacity == 0
in inTstrokeOpacity strokeOpacity;
#endif

#if numid >= 1
in int64_t id;
#endif
#if numid >= 2
in int64_t id1;
#endif
#if numid >= 3
in int64_t id2;
#endif

#if useKey == 1
#if useUkey == 0
in int64_t key;
#endif
#endif

struct Viewport {
  int x;
  int y;
  int width;
  int height;
};

layout(<uniformBufferMemoryLayout>, binding = 0) uniform SHARED_VIEWPORT_UBO {
  Viewport viewport;
};

layout(<uniformBufferMemoryLayout>) uniform FAST_SYMBOL_VERT_UBO_TYPE {
  mat3x2 uVPmatrix;
  float uPivotx;
  float uPivoty;

#if useUshape == 1
  inTshape shape;
#endif
  uint64_t shape_ExpScale;

#if useUx == 1
  inTx x;
#endif
  uint64_t x_ExpScale;

#if useUx2 == 1
  inTx2 x2;
#endif
  uint64_t x2_ExpScale;

#if useUxc == 1
  inTxc xc;
#endif
  uint64_t xc_ExpScale;

#if useUy == 1
  inTy y;
#endif
  uint64_t y_ExpScale;

#if useUy2 == 1
  inTy2 y2;
#endif
  uint64_t y2_ExpScale;

#if useUyc == 1
  inTyc yc;
#endif
  uint64_t yc_ExpScale;

#if useUwidth == 1
  inTwidth width;
#endif
  uint64_t width_ExpScale;

#if useUheight == 1
  inTheight height;
#endif
  uint64_t height_ExpScale;

#if useUopacity == 1
  inTopacity opacity;
#endif
  uint64_t opacity_ExpScale;

#if useUfillColor == 1
  inTfillColor fillColor;
#endif
  uint64_t fillColor_ExpScale;

#if useUfillOpacity == 1
  inTfillOpacity fillOpacity;
#endif
  uint64_t fillOpacity_ExpScale;

#if useUstrokeColor == 1
  inTstrokeColor strokeColor;
#endif
  uint64_t strokeColor_ExpScale;

#if useUstrokeWidth == 1
  inTstrokeWidth strokeWidth;
#endif
  uint64_t strokeWidth_ExpScale;

#if useUstrokeOpacity == 1
  inTstrokeOpacity strokeOpacity;
#endif
  uint64_t strokeOpacity_ExpScale;

float angle;

#if numid > 1
  int id_offsets[numid - 1];
#endif

#if useKey == 1
#if useUkey == 1
  int64_t key;
#endif
  int64_t invalidKey;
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

float unpack_pixel_coord_x(in int64_t xy) {
  return float(xy & 0x7FFF) * 0.25;
}

float unpack_pixel_coord_y(in int64_t xy) {
  return float((xy >> 16) & 0x7FFF) * 0.25;
}

outTshape getshape(in inTshape shape) {
#if inTshapeEnum == outTshapeEnum
  return shape;
#else
  return outTshape(shape);
#endif
}

outTx getx(in inTx x) {
#if inTxEnum == outTxEnum
  return x;
#else
  return outTx(x);
#endif
}

outTx2 getx2(in inTx2 x2) {
#if inTx2Enum == outTx2Enum
  return x2;
#else
  return outTx2(x2);
#endif
}

outTxc getxc(in inTxc xc) {
#if inTxcEnum == outTxcEnum
  return xc;
#else
  return outTxc(xc);
#endif
}

outTy gety(in inTy y) {
#if inTyEnum == outTyEnum
  return y;
#else
  return outTy(y);
#endif
}

outTy2 gety2(in inTy2 y2) {
#if inTy2Enum == outTy2Enum
  return y2;
#else
  return outTy2(y2);
#endif
}

outTyc getyc(in inTyc yc) {
#if inTycEnum == outTycEnum
  return yc;
#else
  return outTyc(yc);
#endif
}

outTwidth getwidth(in inTwidth width) {
#if inTwidthEnum == outTwidthEnum
  return width;
#else
  return outTwidth(width);
#endif
}

outTheight getheight(in inTheight height) {
#if inTheightEnum == outTheightEnum
  return height;
#else
  return outTheight(height);
#endif
}

outTopacity getopacity(in inTopacity opacity) {
#if inTopacityEnum == outTopacityEnum
  return opacity;
#else
  return outTopacity(opacity);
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

outTfillOpacity getfillOpacity(in inTfillOpacity fillOpacity) {
#if inTfillOpacityEnum == outTfillOpacityEnum
  return fillOpacity;
#else
  return outTfillOpacity(fillOpacity);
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

outTstrokeWidth getstrokeWidth(in inTstrokeWidth strokeWidth) {
#if inTstrokeWidthEnum == outTstrokeWidthEnum
  return strokeWidth;
#else
  return outTstrokeWidthEnum(strokeWidth);
#endif
}

outTstrokeOpacity getstrokeOpacity(in inTstrokeOpacity strokeOpacity) {
#if inTstrokeOpacityEnum == outTstrokeOpacityEnum
  return strokeOpacity;
#else
  return outTstrokeOpacity(strokeOpacity);
#endif
}

#define computeX <computeX>
#define computeY <computeY>
#define computeWidth <computeWidth>
#define computeHeight <computeHeight>

inTx projectx(in inTx x) {
  return x;
}

inTx2 projectx2(in inTx2 x) {
  return x;
}

inTxc projectxc(in inTxc x) {
  return x;
}

inTy projecty(in inTy y) {
  return y;
}

inTy2 projecty2(in inTy2 y) {
  return y;
}

inTyc projectyc(in inTyc y) {
  return y;
}

layout(location = 0) flat out uint64_t fId;
// location 1 reserved for accumIdx injection
// location 2 reserved for UV when using angle and geometry shader
layout(location = 3) flat out uint fShapeType;
layout(location = 4) flat out vec4 fSymbolScale;
layout(location = 5) flat out float fPointSize;

layout(location = 6) flat out vec4 fFillColor;
layout(location = 7) flat out vec4 fStrokeColor;
layout(location = 8) flat out float fStrokeWidth;
layout(location = 9) flat out float fApproxMaxCoverage;

void processEmptyVertex() {
  gl_Position = vec4(-10, -10, -10, 0);
  fShapeType = 0;
  fPointSize = 0.0;
}

void processVertex() {
  fShapeType = uint(getshape(shape));

#if computeX == 0
  float finalxPos = float(getx(projectx(x)));
#elif computeX == 1
  float finalxPos = float(getx2(projectx2(x2)));
#else
  float finalxPos = float(getxc(projectxc(xc)));
#endif  // computeX
#if computeY == 0
  float finalyPos = float(gety(projecty(y)));
#elif computeY == 1
  float finalyPos = float(gety2(projecty2(y2)));
#else
  float finalyPos = float(getyc(projectyc(yc)));
#endif  // computeY

  vec2 size;
#if computeWidth == 0
  size.x = float(getwidth(width));
#else
  size.x = float(getx2(projectx2(x2))) - finalxPos;
#endif  // computeWidth
#if computeHeight == 0
  size.y = float(getheight(height));
#else
  size.y = float(gety2(projecty2(y2))) - finalyPos;
#endif  // computeHeight

  // Cull if too small. This will catch NULLS
  if (max(size.x, size.y) < CULL_SIZE) {
    processEmptyVertex();
    return;
  }

  // Grow the point slightly in order to guarantee there are no subpixel gaps between the
  // points when rendering binned heatmaps
#if doHeatmapEdgePad == 1
  size += 0.1;
#endif // doHeatmapEdgePad

  float maxSize = max(size.x, size.y);
  float useStrokeWidth = float(getstrokeWidth(strokeWidth));

  // determine the approximate maximum pixel coverage for the symbol. This is needed
  // for sizes < 1.0
  // TODO: incorporate stroke width?
  fApproxMaxCoverage = min(1.0, size.x) * min(1.0, size.y);

  // always round up otherwise we'll lose strokes that are < 0.5 pixels
  // on shapes that abut the edge of the quad
  fPointSize = maxSize + ceil(useStrokeWidth);

  // TODO: uPivotx/y can be premultiplied
  float pivot_y = fShapeType == WEDGE ? uPivoty + 0.3333 : uPivoty;
  gl_Position = vec4(uPivotx * uVPmatrix[0][0] * size.x + uVPmatrix[0][0] * finalxPos + uVPmatrix[2][0],
                     pivot_y * uVPmatrix[1][1] * size.y + uVPmatrix[1][1] * finalyPos + uVPmatrix[2][1],
                     0.0, 1.0);

  float point_size_padded = fPointSize + NUM_PAD_PIXELS;
  if (fShapeType == CIRCLE) {
    fSymbolScale = vec4(point_size_padded / size.x, point_size_padded / size.y,
                        size.x / point_size_padded, size.y / point_size_padded);
  } else {
    float d = 1.0 / point_size_padded;
    fSymbolScale = vec4(d * size.x, d * size.y, 0.0, 0.0);
  }
  gl_PointSize = point_size_padded;

  fStrokeWidth = useStrokeWidth;
  fFillColor = transformfillColorToRGB(getfillColor(fillColor));
  fFillColor.a *= float(getopacity(opacity)) * float(getfillOpacity(fillOpacity));
  fFillColor = vec4(fFillColor.rgb * fFillColor.a, fFillColor.a);

  fStrokeColor = transformstrokeColorToRGB(getstrokeColor(strokeColor));
  fStrokeColor.a *= float(getopacity(opacity)) * float(getstrokeOpacity(strokeOpacity));
  fStrokeColor = vec4(fStrokeColor.rgb * fStrokeColor.a, fStrokeColor.a);
}

void main() {
#if useKey == 1
  if (key != invalidKey) {
    processVertex();
  } else {
    processEmptyVertex();
  }
#else
  processVertex();
#endif  // useKey

  // ids from queries go from 0 to numrows-1, but since we're storing
  // the ids as unsigned ints, and there isn't a way to specify the
  // clear value for secondary buffers, we need to account for that
  // offset here
#if numid >= 1
  fId = uint64_t(id + 1);
#endif
#if numid >= 2
  int total_bitshift = id_offsets[0];
  fId = (uint64_t(id1 + 1) << total_bitshift) | fId;
#endif
#if numid >= 3
  total_bitshift += id_offsets[1];
  fId = (uint64_t(id2 + 1) << total_bitshift) | fId;
#endif
}
