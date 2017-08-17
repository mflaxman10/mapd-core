#ifndef SYMBOLTEMPLATE_VERT_H_
#define SYMBOLTEMPLATE_VERT_H_

#include <string>

namespace QueryRenderer {
struct SymbolTemplate_Vert {
  static const std::string source;
};

const std::string SymbolTemplate_Vert::source =
    R"glsl(
// VERTEX SHADER

#version 450 core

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

#define useUid <useUid>
#define inTid <inTidType>
#define inTidEnum <inTidEnum>

#define useKey <useKey>
#define useUkey <useUkey>
#define inTkey <inTkeyType>

uniform uint currShapeType;
uniform mat3x2 uViewProjMatrix;
uniform float uPivotx;
uniform float uPivoty;

in float shapeposx;
in float shapeposy;
in float shapeu;
in float shapev;

#define computeX <computeX>
#define computeY <computeY>
#define computeWidth <computeWidth>
#define computeHeight <computeHeight>

#if useUshape == 1
uniform inTshape shape;
#else
in uint shape;
#endif

#if (useUx == 0 && computeX == 0) || (useUx2 == 0 && computeX == 1) || (useUxc == 0 && computeX == 2)
in float x;
#elif useUx == 1 && computeX == 0
uniform inTx x;
#elif useUx2 == 1 && computeX == 1
uniform inTx2 x2;
#elif useUxc == 1 && computeX == 2
uniform inTxc xc;
#endif

#if (useUy == 0 && computeY == 0) || (useUy2 == 0 && computeY == 1) || (useUyc == 0 && computeY == 2)
in float y;
#elif useUy == 1 && computeY == 0
uniform inTy y;
#elif useUy2 == 1 && computeY == 1
uniform inTy2 y2;
#elif useUyc == 1 && computeY == 2
uniform inTyc yc;
#endif

#if (useUwidth == 0 && computeWidth == 0) || (useUx2 == 0 && computeWidth == 1)
in float width;
#elif useUwidth == 1
uniform inTwidth width;
#endif

#if (useUheight == 0 && computeHeight == 0) || (useUy2 == 0 && computeHeight == 1)
uniform inTheight height;
#elif useUheight == 1
in float height;
#endif

#define doFill <doFill>
#define doStroke <doStroke>
#define isFillPass <isFillPass>
#if doFill == 1
#define useUfillColor <useUfillColor>
#define inTfillColor <inTfillColorType>
#define inTfillColorEnum <inTfillColorEnum>
#define outTfillColor <outTfillColorType>
#define outTfillColorEnum <outTfillColorEnum>
#if useUfillColor == 1
uniform inTfillColor fillColor;
#else
in uint fillColor;
#endif
#endif

#if doStroke == 1
#define useUstrokeColor <useUstrokeColor>
#define inTstrokeColor <inTstrokeColorType>
#define inTstrokeColorEnum <inTstrokeColorEnum>
#define outTstrokeColor <outTstrokeColorType>
#define outTstrokeColorEnum <outTstrokeColorEnum>
#if useUstrokeColor == 1
uniform inTstrokeColor strokeColor;
#else
in uint strokeColor;
#endif

#define useUstrokeWidth <useUstrokeWidth>
#define inTstrokeWidth <inTstrokeWidthType>
#define inTstrokeWidthEnum <inTstrokeWidthEnum>
#define outTstrokeWidth <outTstrokeWidthType>
#define outTstrokeWidthEnum <outTstrokeWidthEnum>
#if useUstrokeWidth == 1
uniform inTstrokeWidth strokeWidth;
#else
in float strokeWidth;
#endif

#define useUlineJoin <useUlineJoin>
#if useUlineJoin == 1
uniform int lineJoin;
#else
in int lineJoin;
#endif
#define useUmiterLimit <useUmiterLimit>
#define inTmiterLimit <inTmiterLimitType>
#define outTmiterLimit <outTmiterLimitType>
#if useUmiterLimit == 1
uniform inTmiterLimit miterLimit;
#else
in float miterLimit;
#endif
#endif // doStroke

#if useUid == 1
uniform inTid id;
#else
in inTid id;
#endif

#if isFillPass == 0
// viewport data
struct Viewport
{
  int x;
  int y;
  int width;
  int height;
};
uniform Viewport viewport;

vec2 NDCtoScreen(in float x, in float y) {
  return vec2((x + 1) * (float(viewport.width) / 2.0) + viewport.x, (y + 1) * (float(viewport.height) / 2.0) + viewport.y);
}
#endif // isFillPass

subroutine vec4 UnpackColorSubroutine(in uint);
subroutine uniform UnpackColorSubroutine unpackColor;
subroutine(UnpackColorSubroutine) vec4 unpackRGBAColor(in uint incolorRGB) {
    vec4 color;
    color.r = float((incolorRGB >> 24) & 0xFF) / 255.0;
    color.g = float((incolorRGB >> 16) & 0xFF) / 255.0;
    color.b = float((incolorRGB >> 8) & 0xFF) / 255.0;
    color.a = float(incolorRGB & 0xFF) / 255.0;
    return color;
}

subroutine(UnpackColorSubroutine) vec4 unpackLABColor(in uint incolorLAB) {
    vec4 color;
    color.r = 100.0 * (float((incolorLAB >> 24) & 0xFF) / 255.0);
    color.g = 256.0 * (float((incolorLAB >> 16) & 0xFF) / 255.0) - 128.0;
    color.b = 256.0 * (float((incolorLAB >> 8) & 0xFF) / 255.0) - 128.0;
    color.a = float(incolorLAB & 0xFF) / 255.0;
    return color;
}

#if isFillPass == 1
vec4 getfillColor() {
#if useUfillColor == 1
#if (inTfillColorEnum == INT || inTfillColorEnum == UNSIGNED_INT) && outTfillColorEnum == FLOAT_VEC4
  return unpackColor(fillColor);
#elif inTfillColorEnum == INT64_NV || inTfillColorEnum == UNSIGNED_INT64_NV
  return unpackColor(uint(fillColor));
#else
  return fillColor;
#endif
#else
  return unpackRGBAColor(fillColor);
#endif
}
#else
vec4 getstrokeColor() {
#if useUstrokeColor == 1
#if (inTstrokeColorEnum == INT || inTstrokeColorEnum == UNSIGNED_INT) && outTstrokeColorEnum == FLOAT_VEC4
  return unpackColor(strokeColor);
#elif inTstrokeColorEnum == INT64_NV || inTstrokeColorEnum == UNSIGNED_INT64_NV
  return unpackColor(uint(strokeColor));
#else
  return strokeColor;
#endif
#else
  return unpackRGBAColor(strokeColor);
#endif
}
#endif


////////////////////////////////////////////////////////////////
/**
* Non-interpolated shader outputs.
*/
#if isFillPass == 1
flat out inTid fPrimitiveId;  // the id of the primitive
flat out vec4 fColor;        // the output color of the primitive
flat out uint fShapeType; // the shape type enum val
out vec2 fouterUVCoord;
#else
out inTid gId;
out vec4 gColor;
out float gStrokeWidth;
out int gLineJoin;
out float gMiterLimit;
out uint gShapeType;
out vec2 gouterUVCoord;
out vec2 ginnerUVCoord;
#endif // isFillPass

void processEmptyVertex() {
  gl_Position = vec4(0, 0, 0, 0);
#if isFillPass == 1
  fShapeType = 0;
  fColor = vec4(0, 0, 0, 0);
#else
  gShapeType = 0;
  gColor = vec4(0, 0, 0, 0);
  gStrokeWidth = 0;
  gLineJoin = 0;
  gMiterLimit = 0;
#endif // isFillPass == 1
}

void processVertex() {
  uint shapeType = uint(getshape(shape));
  if (shapeType != currShapeType) {
    processEmptyVertex();
  } else {
#if (useUx == 0 && computeX == 0) || (useUx2 == 0 && computeX == 1) || (useUxc == 0 && computeX == 2)
    float finalxPos = x;
#elif useUx == 1 && computeX == 0
    float finalxPos = float(getx(x));
#elif useUx2 == 1 && computeX == 1
    float finalxPos = float(getx2(x2));
#elif useUxc == 1 && computeX == 2
    float finalxPos = float(getxc(xc));
#endif

#if (useUy == 0 && computeY == 0) || (useUy2 == 0 && computeY == 1) || (useUyc == 0 && computeY == 2)
    float finalyPos = y;
#elif useUy == 1 && computeY == 0
    float finalyPos = float(gety(y));
#elif useUy2 == 1 && computeY == 1
    float finalyPos = float(gety2(y2));
#elif useUyc == 1 && computeY == 2
    float finalyPos = float(getyc(yc));
#endif

#if (useUwidth == 0 && computeWidth == 0) || (useUx2 == 0 && computeWidth == 1)
    float widthToUse = width;
#elif useUwidth == 1 && computeWidth == 0
    float widthToUse = float(getwidth(width));
#elif useUx2 == 1 && computeWidth == 1
    float widthToUse = float(getx2(x2)) - finalxPos;
#endif

#if (useUheight == 0 && computeHeight == 0) || (useUy2 == 0 && computeHeight == 1)
    float heightToUse = height;
#elif useUheight == 1 && computeHeight == 0
    float heightToUse = float(getheight(height));
#elif useUy2 == 1 && computeHeight == 1
    float heightToUse = float(gety2(y2)) - finalyPos;
#endif

#if isFillPass == 0
    float strokeWidth = float(strokeWidth);
    if (shapeType == 0) {
      // bulge the shape's dimensions to account for the circle's stroke
      // The circle is stroked in the fragment shader, unlike poly geom
      widthToUse += sign(widthToUse) * strokeWidth;
      heightToUse += sign(heightToUse) * strokeWidth;
#if computeX != 2
      finalxPos -= strokeWidth / 2.0;
#endif
#if computeY != 2
      finalyPos -= strokeWidth / 2.0;
#endif
      float strokewRatio = strokeWidth / widthToUse;
      float strokewDenom = 1.0 - 2*strokewRatio;
      float strokehRatio = strokeWidth / heightToUse;
      float strokehDenom = 1.0 - 2*strokehRatio;
      if (strokewDenom <= 0 || strokehDenom <= 0) {
        ginnerUVCoord = vec2(0.0);
      } else {
        ginnerUVCoord.x = (shapeu - strokewRatio) / strokewDenom;
        ginnerUVCoord.y = (shapev - strokehRatio) / strokehDenom;
      }
    }
#endif // isFillPass == 0
    mat3x2 mvp = mat3x2(uViewProjMatrix[0][0] * widthToUse, 0, 0, uViewProjMatrix[1][1] * heightToUse,
uViewProjMatrix[0][0] * finalxPos + uViewProjMatrix[2][0], uViewProjMatrix[1][1] * finalyPos + uViewProjMatrix[2][1]);

#if isFillPass == 1
    gl_Position = vec4((shapeposx + uPivotx) * mvp[0][0] + mvp[2][0], (shapeposy + uPivoty) * mvp[1][1] + mvp[2][1], 0.5, 1.0);
    fShapeType = shapeType;
    fColor = getfillColor();
#else
    gl_Position = vec4(NDCtoScreen((shapeposx + uPivotx) * mvp[0][0] + mvp[2][0], (shapeposy + uPivoty) *
mvp[1][1] + mvp[2][1]), 0.5, 1.0);
    gShapeType = shapeType;
    gColor = getstrokeColor();
    gStrokeWidth = strokeWidth;
    gLineJoin = lineJoin;
    if (gLineJoin == 2) {
      gMiterLimit = float(getmiterLimit(miterLimit));
    }
#endif // isFillPass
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
#endif // useKey

  // ids from queries go from 0 to numrows-1, but since we're storing
  // the ids as unsigned ints, and there isn't a way to specify the
  // clear value for secondary buffers, we need to account for that
  // offset here
#if isFillPass == 1
  fPrimitiveId = id + 1;
  fouterUVCoord = vec2(shapeu, shapev);
#else
  gId = id + 1;
  gouterUVCoord = vec2(shapeu, shapev);
#endif
}
)glsl";

}  // namespace QueryRenderer

#endif  // SYMBOLTEMPLATE_VERT_H_
