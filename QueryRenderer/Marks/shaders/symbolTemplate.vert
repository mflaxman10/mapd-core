// VERTEX SHADER

#include <Marks/colorConvertSubroutines.glsl>
#include <Marks/typeDefines.glsl>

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

in float shapeposx;
in float shapeposy;
in float shapeu;
in float shapev;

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

#define isFillPass <isFillPass>
#if isFillPass == 1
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
#else  // isFillPass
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

#define useUlineJoin <useUlineJoin>
#if useUlineJoin == 0
in int lineJoin;
#endif

#define useUmiterLimit <useUmiterLimit>
#define inTmiterLimit <inTmiterLimitType>
#define outTmiterLimit <outTmiterLimitType>
#if useUmiterLimit == 0
in inTmiterLimit miterLimit;
#endif
#endif  // isFillPass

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

#if IS_OPENGL_DRIVER
layout(std140) uniform PUSH_CONSTANTS {
#else
layout(push_constant) uniform PUSH_CONSTANTS {
#endif
  uint32_t currShapeType;
} pushConstants;

layout(<uniformBufferMemoryLayout>, binding = 0) uniform SHARED_VIEWPORT_UBO {
  Viewport viewport;
};

layout(<uniformBufferMemoryLayout>) uniform SYMBOL_VERT_UBO_TYPE {
  uint totalNumInstances;
  mat3x2 uViewProjMatrix;
  float uPivotx;
  float uPivoty;
  float uSinAngle;
  float uCosAngle;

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

#if isFillPass == 1
#if useUfillColor == 1
  inTfillColor fillColor;
#endif
  uint64_t fillColor_ExpScale;

#if useUfillOpacity == 1
  inTfillOpacity fillOpacity;
#endif
  uint64_t fillOpacity_ExpScale;
#else  // isFillPass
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

#if useUlineJoin == 1
  int lineJoin;
#endif
#if useUmiterLimit == 1
  inTmiterLimit miterLimit;
#endif
  uint64_t miterLimit_ExpScale;
#endif  // isFillPass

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

// Color conversion stubs
#if isFillPass == 1
vec4 transformfillColorToRGB(in vec4 c) {
  return c;
}
vec4 unpackfillColor(in uint c) {
  return vec4(0);
}
#else
vec4 transformstrokeColorToRGB(in vec4 c) {
  return c;
}
vec4 unpackstrokeColor(in uint c) {
  return vec4(0);
}
#endif

#if isFillPass == 1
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
#else  // isFillPass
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

outTmiterLimit getmiterLimit(in inTmiterLimit miterLimit) {
#if inTmiterLimitEnum == outTmiterLimitEnum
  return miterLimit;
#else
  return outTmiterLimitEnum(miterLimit)
#endif
}

outTstrokeOpacity getstrokeOpacity(in inTstrokeOpacity strokeOpacity) {
#if inTstrokeOpacityEnum == outTstrokeOpacityEnum
  return strokeOpacity;
#else
  return outTstrokeOpacity(strokeOpacity);
#endif
}

vec2 NDCtoScreen(in vec2 p) {
  return vec2((p.x + 1) * (float(viewport.width) * 0.5) + viewport.x,
              (p.y + 1) * (float(viewport.height) * 0.5) + viewport.y);
}
#endif  // isFillPass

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

#define isCircle <isCircle>

////////////////////////////////////////////////////////////////
/**
 * Non-interpolated shader outputs.
 */
#if isFillPass == 1 || isCircle == 1
layout(location = 0) flat out uint64_t fId;  // the id of the primitive
// location 1 reserved for accumIdx injection
layout(location = 2) flat out vec4 fColor;   // the output color of the primitive
#if isCircle == 1
layout(location = 3) flat out float fWidth;
layout(location = 4) flat out float fHeight;
layout(location = 5) out vec2 fouterUVCoord;
#if isFillPass == 0
layout(location = 6) out vec2 finnerUVCoord;
layout(location = 7) flat out float fStrokeWidth;
#endif  // isFillPass == 0
#endif  // isCircle == 1
#else
layout(location = 0) out uint64_t gId;
// location 1 reserved for accumIdx injection
layout(location = 2) out float gOpacity;
layout(location = 3) out vec4 gColor;
layout(location = 4) out float gStrokeWidth;
layout(location = 5) out float gStrokeOpacity;
layout(location = 6) out int gLineJoin;
layout(location = 7) out float gMiterLimit;
#endif  // isFillPass

#define computeX <computeX>
#define computeY <computeY>
#define computeWidth <computeWidth>
#define computeHeight <computeHeight>
void processEmptyVertex() {
  gl_Position = vec4(-10, -10, -10, 0);
#if isFillPass == 1 || isCircle == 1
  fColor = vec4(0, 0, 0, 0);
#if isCircle == 1
  fWidth = 0;
  fHeight = 0;
  fouterUVCoord = vec2(0);
#if isFillPass == 0
  finnerUVCoord = vec2(0);
  fStrokeWidth = 0;
#endif
#endif
#else
  gOpacity = 0.0;
  gColor = vec4(0, 0, 0, 0);
  gStrokeWidth = 0;
  gStrokeOpacity = 0;
  gLineJoin = 0;
  gMiterLimit = 0;
#endif  // isFillPass == 1
}

void processVertex() {
  uint shapeType = uint(getshape(shape));
  if (shapeType != pushConstants.currShapeType) {
    processEmptyVertex();
  } else {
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
    float widthToUse = float(getwidth(width));
#else
    float widthToUse = float(getx2(projectx2(x2))) - finalxPos;
#endif  // computeWidth
#if computeHeight == 0
    float heightToUse = float(getheight(height));
#else
    float heightToUse = float(gety2(projecty2(y2))) - finalyPos;
#endif  // computeHeight

#if isFillPass == 0
    float finalStrokeWidth = float(getstrokeWidth(strokeWidth));
#if isCircle == 1
    // bulge the shape's dimensions to account for the circle's stroke
    // The circle is stroked in the fragment shader, unlike poly geom
    widthToUse += sign(widthToUse) * finalStrokeWidth;
    heightToUse += sign(heightToUse) * finalStrokeWidth;
#if computeX != 2
    finalxPos -= finalStrokeWidth / 2.0;
#endif
#if computeY != 2
    finalyPos -= finalStrokeWidth / 2.0;
#endif
    float strokewRatio = finalStrokeWidth / widthToUse;
    float strokewDenom = 1.0 - 2 * strokewRatio;
    float strokehRatio = finalStrokeWidth / heightToUse;
    float strokehDenom = 1.0 - 2 * strokehRatio;
    if (strokewDenom <= 0 || strokehDenom <= 0) {
      finnerUVCoord = vec2(0.0);
    } else {
      finnerUVCoord.x = (shapeu - strokewRatio) / strokewDenom;
      finnerUVCoord.y = (shapev - strokehRatio) / strokehDenom;
    }
#endif  // isCircle == 1
#endif  // isFillPass == 0
    vec2 vpScale = vec2(uViewProjMatrix[0][0], uViewProjMatrix[1][1]);
    vec2 vpTranslate = vec2(uViewProjMatrix[0][0] * finalxPos + uViewProjMatrix[2][0],
                            uViewProjMatrix[1][1] * finalyPos + uViewProjMatrix[2][1]);
#if useUangle == 0
    float theta = float(getangle(angle));
    if (uint(getangleUnit(angleUnit)) == 1) {
      theta = radians(theta);
    }
    float sinAngle = sin(-theta);
    float cosAngle = cos(-theta);
    mat2 modelViewTM = mat2(cosAngle * vpScale.x, -sinAngle * vpScale.x,
                            sinAngle * vpScale.y, cosAngle * vpScale.y);
#else  // useUangle
    mat2 modelViewTM = mat2(uCosAngle * vpScale.x, -uSinAngle * vpScale.x,
                            uSinAngle * vpScale.y, uCosAngle * vpScale.y);
#endif
    vec2 shape_pt = vec2((shapeposx + uPivotx) * widthToUse,
                         (shapeposy + uPivoty) * heightToUse) * modelViewTM + vpTranslate;

#if isFillPass == 1 || isCircle == 1
    gl_Position = vec4(
        shape_pt,
        clamp(float(gl_InstanceID + 1) / float(totalNumInstances), 0.0, 1.0),
        1.0);

#if isCircle == 1
    fWidth = widthToUse;
    fHeight = heightToUse;
    fouterUVCoord = vec2(shapeu, shapev);
#if isFillPass == 1
    fColor = transformfillColorToRGB(getfillColor(fillColor));
    fColor.a *= float(getopacity(opacity)) * float(getfillOpacity(fillOpacity));
#else
    fColor = transformstrokeColorToRGB(getstrokeColor(strokeColor));
    fColor.a *= float(getopacity(opacity)) * float(getstrokeOpacity(strokeOpacity));
    fStrokeWidth = finalStrokeWidth;
#endif
#else
    fColor = transformfillColorToRGB(getfillColor(fillColor));
    fColor.a *= float(getopacity(opacity)) * float(getfillOpacity(fillOpacity));
#endif
#else
    // start stroke output data
    gl_Position = vec4(
        NDCtoScreen(shape_pt),
        clamp(float(gl_InstanceID + 1) / float(totalNumInstances), 0.0, 1.0),
        1.0);

    gOpacity = float(getopacity(opacity));
    gColor = transformstrokeColorToRGB(getstrokeColor(strokeColor));

    gStrokeWidth = finalStrokeWidth;
    gStrokeOpacity = float(getstrokeOpacity(strokeOpacity));
    gLineJoin = lineJoin;
    gMiterLimit = float(getmiterLimit(miterLimit));
    // end stroke output data
#endif  // isFillPass
  }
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
  uint64_t outId = uint64_t(id + 1);
#if numid >= 2
  int total_bitshift = id_offsets[0];
  outId = (uint64_t(id1 + 1) << total_bitshift) | outId;
#endif
#if numid >= 3
  total_bitshift += id_offsets[1];
  outId = (uint64_t(id2 + 1) << total_bitshift) | outId;
#endif
#if isFillPass == 1 || isCircle == 1
  fId = outId;
#else
  gId = outId;
#endif
#endif
}
