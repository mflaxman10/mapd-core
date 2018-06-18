#ifndef FASTSYMBOLTEMPLATE_VERT_H_
#define FASTSYMBOLTEMPLATE_VERT_H_

#include <string>

namespace QueryRenderer {
struct FastSymbolTemplate_Vert {
  static const std::string source;
};

const std::string FastSymbolTemplate_Vert::source =
    R"glsl(
// VERTEX SHADER

#version 450 core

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

<colorConvertSubroutines> subroutine uniform TransformColorToRGBSubroutine transformfillColorToRGB;
subroutine uniform TransformColorToRGBSubroutine transformstrokeColorToRGB;
subroutine uniform UnpackColorSubroutine unpackfillColor;
subroutine uniform UnpackColorSubroutine unpackstrokeColor;

outTfillColor getfillColor(in inTfillColor fillColor) {
#if (inTfillColorEnum == INT || inTfillColorEnum == UNSIGNED_INT) && outTfillColorEnum == FLOAT_VEC4
  return unpackFillColor(fillColor);
#elif inTfillColorEnum == INT64_NV || inTfillColorEnum == UNSIGNED_INT64_NV
  return unpackFillColor(uint(fillColor));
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
#if (inTstrokeColorEnum == INT || inTstrokeColorEnum == UNSIGNED_INT) && outTstrokeColorEnum == FLOAT_VEC4
  return unpackStrokeColor(strokeColor);
#elif inTstrokeColorEnum == INT64_NV || inTstrokeColorEnum == UNSIGNED_INT64_NV
  return unpackStrokeColor(uint(strokeColor));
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

uniform mat3x2 uViewProjMatrix;
uniform float uPivotx;
uniform float uPivoty;

#define computeX <computeX>
#define computeY <computeY>
#define computeWidth <computeWidth>
#define computeHeight <computeHeight>

struct Viewport {
  int x;
  int y;
  int width;
  int height;
};
uniform Viewport viewport;

vec2 NDCtoScreen(in float x, in float y) {
  return vec2((x + 1) * (float(viewport.width) / 2.0) + viewport.x,
              (y + 1) * (float(viewport.height) / 2.0) + viewport.y);
}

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

////////////////////////////////
// Shader defines
#define MAX_SYMBOL_VERTS 5

#define FLAG_SYMMETRY (1 << 0)
#define FLAG_CIRCLE (1 << 1)
#define FLAG_TRIANGLE (1 << 2)

#define CIRCLE 0
#define SQUARE 1
#define CROSS 2
#define DIAMOND 3
#define TRI_UP 4
#define TRI_DOWN 5
#define TRI_RIGHT 6
#define TRI_LEFT 7
#define HEX_HORIZ 8
#define HEX_VERT 9

#define NUM_SYMBOL_TYPES 10

flat out inTid fId;
flat out vec4 fFillColor;
flat out vec4 fStrokeColor;
flat out float fStrokeWidth;
flat out vec2 fSymbolVerts[MAX_SYMBOL_VERTS];
flat out int fSegmentCount;
flat out int fSymbolFlags;
flat out float fPointSize;
flat out float fApproxMaxCoverage;

void processEmptyVertex() {
  gl_Position = vec4(-10, -10, -10, 0);
  fSegmentCount = 0;
  fSymbolFlags = 0;
  fPointSize = 0.0;
}

void processVertex() {
  uint shapeType = uint(getshape(shape));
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
  float size_x = float(getwidth(width));
#else
  float size_x = float(getx2(projectx2(x2))) - finalxPos;
#endif  // computeWidth
#if computeHeight == 0
  float size_y = float(getheight(height));
#else
  float size_y = float(gety2(projecty2(y2))) - finalyPos;
#endif  // computeHeight

  vec2 screenPt = vec2(finalxPos, finalyPos);

  // Grow the point slightly in order to guarantee there are no subpixel gaps between the points
  // when rendering binned heatmaps
  size_x += 0.1;
  size_y += 0.1;

  float maxSize = max(size_x, size_y);
  float useStrokeWidth = float(getstrokeWidth(strokeWidth));

  // determine the approximate maximum pixel coverage for the symbol. This is needed
  // for sizes < 1.0
  // TODO: incorporate stroke width?
  fApproxMaxCoverage = min(1.0, size_x) * min(1.0, size_y);
  
  // always round up otherwise we'll lose strokes that are < 0.5 pixels
  // on shapes that abut the edge of the quad
  fPointSize = maxSize + ceil(useStrokeWidth);

  mat3x2 mvp = mat3x2(uViewProjMatrix[0][0] * size_x, 0, 0,
                      uViewProjMatrix[1][1] * size_y,
                      uViewProjMatrix[0][0] * screenPt.x + uViewProjMatrix[2][0],
                      uViewProjMatrix[1][1] * screenPt.y + uViewProjMatrix[2][1]);

  gl_Position = vec4(uPivotx * mvp[0][0] + mvp[2][0], uPivoty * mvp[1][1] + mvp[2][1], 0.0, 1.0);

  float d = 1.0 / fPointSize;
  vec2 scale = vec2(size_x * d, size_y * d);

  switch (shapeType) {
    case CIRCLE:
      fSymbolFlags = FLAG_CIRCLE;
      fSegmentCount = 0;
      fSymbolVerts[0].x = fPointSize / size_x;
      fSymbolVerts[0].y = fPointSize / size_y;
      fSymbolVerts[1].x = size_x / fPointSize;
      fSymbolVerts[1].y = size_y / fPointSize;
      break;

    case SQUARE:
      fSymbolFlags = FLAG_SYMMETRY;
      fSegmentCount = 2;
      fSymbolVerts[0] = vec2(0.0, scale.y);
      fSymbolVerts[1] = vec2(scale.x, scale.y);
      fSymbolVerts[2] = vec2(scale.x, 0.0);
      break;

    case CROSS:
      fSymbolFlags = FLAG_SYMMETRY;
      fSegmentCount = 4;
      fSymbolVerts[0] = vec2(0.0, scale.y);
      fSymbolVerts[1] = vec2(0.3333 * scale.x, scale.y);
      fSymbolVerts[2] = vec2(0.3333 * scale.x, 0.3333 * scale.y);
      fSymbolVerts[3] = vec2(scale.x, 0.3333 * scale.y);
      fSymbolVerts[4] = vec2(scale.x, 0.0);
      break;

    case DIAMOND:
      fSymbolFlags = FLAG_SYMMETRY;
      fSegmentCount = 1;
      fSymbolVerts[0] = vec2(0.0, scale.y);
      fSymbolVerts[1] = vec2(scale.x, 0.0);
      break;

    case TRI_UP:
      fSymbolFlags = FLAG_TRIANGLE;
      fSegmentCount = 3;
      fSymbolVerts[0] = vec2(0.0, scale.y);
      fSymbolVerts[2] = vec2(scale.x, -scale.y);
      fSymbolVerts[1] = vec2(-scale.x, -scale.y);
      fSymbolVerts[3] = vec2(0.0, scale.y);
      break;

    case TRI_DOWN:
      fSymbolFlags = FLAG_TRIANGLE;
      fSegmentCount = 3;
      fSymbolVerts[0] = vec2(0.0, -scale.y);
      fSymbolVerts[1] = vec2(-scale.x, scale.y);
      fSymbolVerts[2] = vec2(scale.x, scale.y);
      fSymbolVerts[3] = vec2(0.0, -scale.y);
      break;

    case TRI_LEFT:
      fSymbolFlags = FLAG_TRIANGLE;
      fSegmentCount = 3;
      fSymbolVerts[0] = vec2(-scale.x, 0.0);
      fSymbolVerts[1] = vec2(scale.x, -scale.y);
      fSymbolVerts[2] = vec2(scale.x, scale.y);
      fSymbolVerts[3] = vec2(-scale.x, 0.0);
      break;

    case TRI_RIGHT:
      fSymbolFlags = FLAG_TRIANGLE;
      fSegmentCount = 3;
      fSymbolVerts[0] = vec2(scale.x, 0.0);
      fSymbolVerts[1] = vec2(-scale.x, scale.y);
      fSymbolVerts[2] = vec2(-scale.x, -scale.y);
      fSymbolVerts[3] = vec2(scale.x, 0.0);
      break;

    case HEX_HORIZ:
      fSymbolFlags = FLAG_SYMMETRY;
      fSegmentCount = 2;
      fSymbolVerts[0] = vec2(0.0, scale.y);
      fSymbolVerts[1] = vec2(scale.x, 0.5 * scale.y);
      fSymbolVerts[2] = vec2(scale.x, 0.0);
      break;

    case HEX_VERT:
      fSymbolFlags = FLAG_SYMMETRY;
      fSegmentCount = 2;
      fSymbolVerts[0] = vec2(0.0, scale.y);
      fSymbolVerts[1] = vec2(0.5 * scale.x, scale.y);
      fSymbolVerts[2] = vec2(scale.x, 0.0);
      break;
  }

  gl_PointSize = fPointSize;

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
  fId = id + 1;
}

)glsl";

}  // namespace QueryRenderer

#endif  // FASTSYMBOLTEMPLATE_VERT_H_
