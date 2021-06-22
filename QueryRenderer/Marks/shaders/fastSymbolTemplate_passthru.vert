// VERTEX SHADER
#include <Marks/typeDefines.glsl>
#include <Marks/colorConvertSubroutines.glsl>

#include <Marks/fastSymbolDefines.glsl>

// Color conversion stubs
vec4 transformfillColorToRGB(in vec4 c) { return c; }
vec4 transformstrokeColorToRGB(in vec4 c) { return c; }
vec4 unpackfillColor(in uint c) { return vec4(0); }
vec4 unpackstrokeColor(in uint c) { return vec4(0); }

// Set to 1 to handle accumulation rendering in a geometry shader
// The injected scale will add the necessary interface block output
// as "out int gAccumIdx"
#define supportsGeoAccum 1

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

#define useUangle <useUangle>
#define inTangle <inTangleType>
#define inTangleEnum <inTangleEnum>
#define outTangle <outTangleType>
#define outTangleEnum <outTangleEnum>

#define useUangleUnit <useUangleUnit>
#define inTangleUnit <inTangleUnitType>
#define inTangleUnitEnum <inTangleUnitEnum>
#define outTangleUnit <outTangleUnitType>
#define outTangleUnitEnum <outTangleUnitEnum>

#define numid <numid>

#define useKey <useKey>
#define useUkey <useUkey>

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

#if useUangle == 0
in inTangle angle;
#endif

#if useUangleUnit == 0
in inTangleUnit angleUnit;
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

#if useUangle == 1
  inTangle angle;
#endif
  uint64_t angle_ExpScale;

#if useUangleUnit == 1
  inTangleUnit angleUnit;
#endif
  uint64_t angleUnit_ExpScale;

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

outTshape getshape(in inTshape shape) {
#if inTshapeEnum == outTshapeEnum
  return shape;
#else
  return outTshape(shape);
#endif
}

outTangle getangle(in inTangle angle) {
#if inTangleEnum == outTangleEnum
  return angle;
#else
  return outTangle(angle);
#endif
}

outTangleUnit getangleUnit(in inTangleUnit angleUnit) {
#if inTangleUnitEnum == outTangleUnitEnum
  return angleUnit;
#else
  return outTangleUnit(angleUnit);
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

layout(location = 0) flat out uint64_t gId;
// location 1 reserved for accumIdx
layout(location = 2) flat out vec4 gFillColor;
layout(location = 3) flat out vec4 gStrokeColor;
layout(location = 4) flat out float gStrokeWidth;
layout(location = 5) flat out uint gShapeType;
layout(location = 6) flat out vec2 gPointSize;
#if useUangle == 0
layout(location = 7) flat out float gAngle;
#endif

void processEmptyVertex() {
  gl_Position = vec4(-10, -10, -10, 0);
  // Use NUM_SYMBOL_TYPES as a dead vertex sentinel
  gShapeType = NUM_SYMBOL_TYPES;
}

void processVertex() {
  gShapeType = uint(getshape(shape));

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

#if computeWidth == 0
  gPointSize.x = float(getwidth(width));
#else
  gPointSize.x = float(getx2(projectx2(x2))) - finalxPos;
#endif  // computeWidth
#if computeHeight == 0
  gPointSize.y = float(getheight(height));
#else
  gPointSize.y = float(gety2(projecty2(y2))) - finalyPos;
#endif  // computeHeight

  // Skip adding the pad and return if the point is too small to render
  // The geometry shader will check the point size and bail
  if (max(gPointSize.x, gPointSize.y) < 0.1) {
    return;
  }

  gl_Position = vec4(finalxPos, finalyPos, 0.0, 1.0);

#if useUangle == 0
  gAngle = float(getangle(angle));
  if (uint(getangleUnit(angleUnit)) == 1) {
    gAngle = radians(gAngle);
  }
#endif // useUangle

  gFillColor = transformfillColorToRGB(getfillColor(fillColor));
  gFillColor.a *= float(getopacity(opacity)) * float(getfillOpacity(fillOpacity));
  gFillColor = vec4(gFillColor.rgb * gFillColor.a, gFillColor.a);

  gStrokeWidth = float(getstrokeWidth(strokeWidth));

  gStrokeColor = transformstrokeColorToRGB(getstrokeColor(strokeColor));
  gStrokeColor.a *= float(getopacity(opacity)) * float(getstrokeOpacity(strokeOpacity));
  gStrokeColor = vec4(gStrokeColor.rgb * gStrokeColor.a, gStrokeColor.a);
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
}
