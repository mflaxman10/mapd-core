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

#define useUopacity <useUopacity>
#define inTopacity <inTopacityType>
#define inTopacityEnum <inTopacityEnum>
#define outTopacity <outTopacityType>
#define outTopacityEnum <outTopacityEnum>
    
#define useUid <useUid>
#define inTid <inTidType>
#define inTidEnum <inTidEnum>

#define useKey <useKey>
#define useUkey <useUkey>
#define inTkey <inTkeyType>

#if EXT_GL_NV_gpu_shader5 == 1 || EXT_GL_AMD_gpu_shader_int64 == 1 || EXT_GL_ARB_gpu_shader5 == 1
#define EXP_TYPE uint64_t
  #else
#define EXP_TYPE uint
#endif

uniform uint currShapeType;
uniform uint totalNumInstances;
uniform mat3x2 uViewProjMatrix;
uniform float uPivotx;
uniform float uPivoty;

in float shapeposx;
in float shapeposy;
in float shapeu;
in float shapev;

#if useUshape == 1
uniform inTshape shape;
#else
in inTshape shape;
#endif
uniform EXP_TYPE shape_ExpScale;

#if useUx == 1
uniform inTx x;
#else
in inTx x;
#endif
uniform EXP_TYPE x_ExpScale;

#if useUx2 == 1
uniform inTx2 x2;
#else
in inTx2 x2;
#endif
uniform EXP_TYPE x2_ExpScale;

#if useUxc == 1
uniform inTxc xc;
#else
in inTxc xc;
#endif
uniform EXP_TYPE xc_ExpScale;

#if useUy == 1
uniform inTy y;
#else
in inTy y;
#endif
uniform EXP_TYPE y_ExpScale;

#if useUy2 == 1
uniform inTy2 y2;
#else
in inTy2 y2;
#endif
uniform EXP_TYPE y2_ExpScale;

#if useUyc == 1
uniform inTyc yc;
#else
in inTyc yc;
#endif
uniform EXP_TYPE yc_ExpScale;

#if useUwidth == 1
uniform inTwidth width;
#else
in inTwidth width;
#endif
uniform EXP_TYPE width_ExpScale;

#if useUheight == 1
uniform inTheight height;
#else
in inTheight height;
#endif
uniform EXP_TYPE height_ExpScale;

#if useUopacity == 1
uniform inTopacity opacity;
#else
in inTopacity opacity;
#endif
uniform EXP_TYPE opacity_ExpScale;
    
#define isFillPass <isFillPass>
#if isFillPass == 1
  #define useUfillColor <useUfillColor>
  #define inTfillColor <inTfillColorType>
  #define inTfillColorEnum <inTfillColorEnum>
  #define outTfillColor <outTfillColorType>
  #define outTfillColorEnum <outTfillColorEnum>
  #if useUfillColor == 1
    uniform inTfillColor fillColor;
  #else
    in inTfillColor fillColor;
  #endif
  uniform EXP_TYPE fillColor_ExpScale;
    
  #define useUfillOpacity <useUfillOpacity>
  #define inTfillOpacity <inTfillOpacityType>
  #define inTfillOpacityEnum <inTfillOpacityEnum>
  #define outTfillOpacity <outTfillOpacityType>
  #define outTfillOpacityEnum <outTfillOpacityEnum> 
    
  #if useUfillOpacity == 1
  uniform inTfillOpacity fillOpacity;
  #else
  in inTfillOpacity fillOpacity;
  #endif
  uniform EXP_TYPE fillOpacity_ExpScale;
#else // isFillPass
  #define useUstrokeColor <useUstrokeColor>
  #define inTstrokeColor <inTstrokeColorType>
  #define inTstrokeColorEnum <inTstrokeColorEnum>
  #define outTstrokeColor <outTstrokeColorType>
  #define outTstrokeColorEnum <outTstrokeColorEnum>
  #if useUstrokeColor == 1
    uniform inTstrokeColor strokeColor;
  #else
    in inTstrokeColor strokeColor;
  #endif
  uniform EXP_TYPE strokeColor_ExpScale;

  #define useUstrokeWidth <useUstrokeWidth>
  #define inTstrokeWidth <inTstrokeWidthType>
  #define inTstrokeWidthEnum <inTstrokeWidthEnum>
  #define outTstrokeWidth <outTstrokeWidthType>
  #define outTstrokeWidthEnum <outTstrokeWidthEnum>
  #if useUstrokeWidth == 1
    uniform inTstrokeWidth strokeWidth;
  #else
    in inTstrokeWidth strokeWidth;
  #endif
  uniform EXP_TYPE strokeWidth_ExpScale;

  #define useUstrokeOpacity <useUstrokeOpacity>
  #define inTstrokeOpacity <inTstrokeOpacityType>
  #define inTstrokeOpacityEnum <inTstrokeOpacityEnum>
  #define outTstrokeOpacity <outTstrokeOpacityType>
  #define outTstrokeOpacityEnum <outTstrokeOpacityEnum> 
      
  #if useUstrokeOpacity == 1
  uniform inTstrokeOpacity strokeOpacity;
  #else
  in inTstrokeOpacity strokeOpacity;
  #endif
  uniform EXP_TYPE strokeOpacity_ExpScale;
    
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
    in inTmiterLimit miterLimit;
  #endif
  uniform EXP_TYPE miterLimit_ExpScale;
#endif // isFillPass

#if useUid == 1
uniform inTid id;
#else
in inTid id;
#endif

#if useKey == 1
#if useUkey == 1
uniform inTkey key;
#else
in inTkey key;
#endif
uniform inTkey invalidKey;
#endif

// TODO(croot): create general conversion utilities somewhere
// that can be added via #include
double convertDecimalToDouble(in int64_t val, in EXP_TYPE scale) {
    return double(val) / double(scale);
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

<colorConvertSubroutines>
#if isFillPass == 1
subroutine uniform TransformColorToRGBSubroutine transformfillColorToRGB;
subroutine uniform UnpackColorSubroutine unpackfillColor;
#else
subroutine uniform TransformColorToRGBSubroutine transformstrokeColorToRGB;
subroutine uniform UnpackColorSubroutine unpackstrokeColor;
#endif
    
// NOTE(adb): Moving viewport struct so we can have access to x and y for projections during the stroke pass
// viewport data
struct Viewport
{
  int x;
  int y;
  int width;
  int height;
};
uniform Viewport viewport;

#if isFillPass == 1
outTfillColor getfillColor(in inTfillColor fillColor) {
#if (inTfillColorEnum == INT || inTfillColorEnum == UNSIGNED_INT) && outTfillColorEnum == FLOAT_VEC4
    return unpackfillColor(fillColor);
#elif inTfillColorEnum == INT64_NV || inTfillColorEnum == UNSIGNED_INT64_NV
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
#else // isFillPass
outTstrokeColor getstrokeColor(in inTstrokeColor strokeColor) {
#if (inTstrokeColorEnum == INT || inTstrokeColorEnum == UNSIGNED_INT) && outTstrokeColorEnum == FLOAT_VEC4
    return unpackstrokeColor(strokeColor);
#elif inTstrokeColorEnum == INT64_NV || inTstrokeColorEnum == UNSIGNED_INT64_NV
    return unpackstrokeColor(uint(strokeColor));
#else
    return strokeColor;
#endif
}

outTstrokeWidth getstrokeWidth(in inTstrokeWidth strokeWidth)  {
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
    
vec2 NDCtoScreen(in float x, in float y) {
  return vec2((x + 1) * (float(viewport.width) / 2.0) + viewport.x, (y + 1) * (float(viewport.height) / 2.0) +
viewport.y);
}
#endif // isFillPass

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
flat out inTid fId;  // the id of the primitive
flat out vec4 fColor;         // the output color of the primitive
#if isCircle == 1
flat out float fWidth;
flat out float fHeight;
out vec2 fouterUVCoord;
#if isFillPass == 0
out vec2 finnerUVCoord;
flat out float fStrokeWidth;
#endif // isFillPass == 0
#endif // isCircle == 1
#else
out inTid gId;
out float gOpacity;
out vec4 gColor;
out float gStrokeWidth;
out float gStrokeOpacity;
out int gLineJoin;
out float gMiterLimit;
#endif // isFillPass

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
#endif // isFillPass == 1
}


void processVertex() {
  uint shapeType = uint(getshape(shape));
  if (shapeType != currShapeType) {
    processEmptyVertex();
  } else {
#if computeX == 0
    float finalxPos = float(getx(projectx(x)));
#elif computeX == 1
    float finalxPos = float(getx2(projectx2(x2)));
#else
    float finalxPos = float(getxc(projectxc(xc)));
#endif // computeX
#if computeY == 0
    float finalyPos = float(gety(projecty(y)));
#elif computeY == 1
    float finalyPos = float(gety2(projecty2(y2)));
#else
    float finalyPos = float(getyc(projectyc(yc)));
#endif // computeY
#if computeWidth == 0
    float widthToUse = float(getwidth(width));
#else
    float widthToUse = float(getx2(projectx2(x2))) - finalxPos;
#endif // computeWidth
#if computeHeight == 0
    float heightToUse = float(getheight(height));
#else
    float heightToUse = float(gety2(projecty2(y2))) - finalyPos;
#endif // computeHeight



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
    float strokewDenom = 1.0 - 2*strokewRatio;
    float strokehRatio = finalStrokeWidth / heightToUse;
    float strokehDenom = 1.0 - 2*strokehRatio;
    if (strokewDenom <= 0 || strokehDenom <= 0) {
      finnerUVCoord = vec2(0.0);
    } else {
      finnerUVCoord.x = (shapeu - strokewRatio) / strokewDenom;
      finnerUVCoord.y = (shapev - strokehRatio) / strokehDenom;
    }
#endif // isCircle == 1
#endif // isFillPass == 0
    // vec2 screenPt = floor(vec2(finalxPos, finalyPos)) + vec2(0.5) - vec2(uPivotx, uPivoty);
    vec2 screenPt = vec2(finalxPos, finalyPos);
    mat3x2 mvp = mat3x2(uViewProjMatrix[0][0] * widthToUse, 0, 0, uViewProjMatrix[1][1] * heightToUse,
uViewProjMatrix[0][0] * screenPt.x + uViewProjMatrix[2][0], uViewProjMatrix[1][1] * screenPt.y +
uViewProjMatrix[2][1]);

#if isFillPass == 1 || isCircle == 1
    gl_Position = vec4((shapeposx + uPivotx) * mvp[0][0] + mvp[2][0], (shapeposy + uPivoty) * mvp[1][1] +
mvp[2][1], max(-1.0, min(2.0 * float(gl_InstanceID) / float(totalNumInstances) - 1.0, 1.0)), 1.0);
    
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
    gl_Position = vec4(NDCtoScreen((shapeposx + uPivotx) * mvp[0][0] + mvp[2][0], (shapeposy + uPivoty) *
mvp[1][1] + mvp[2][1]), max(-1.0, min(1.0, 2.0 * float(gl_InstanceID) / float(totalNumInstances) - 1.0)), 1.0);
    
    gOpacity = float(getopacity(opacity));
    gColor = transformstrokeColorToRGB(getstrokeColor(strokeColor));
    
    gStrokeWidth = finalStrokeWidth;
    gStrokeOpacity = float(getstrokeOpacity(strokeOpacity));
    gLineJoin = lineJoin;
    if (gLineJoin == 2) {
      gMiterLimit = float(getmiterLimit(miterLimit));
    }
    // end stroke output data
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
#if isFillPass == 1 || isCircle == 1
  fId = id + 1;
#else
  gId = id + 1;
#endif
}
)glsl";

}  // namespace QueryRenderer

#endif  // SYMBOLTEMPLATE_VERT_H_
