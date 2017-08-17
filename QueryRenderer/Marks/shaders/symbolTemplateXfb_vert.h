#ifndef SYMBOLTEMPLATEXFB_VERT_H_
#define SYMBOLTEMPLATEXFB_VERT_H_

#include <string>

namespace QueryRenderer {
struct SymbolTemplateXfb_Vert {
  static const std::string source;
};

const std::string SymbolTemplateXfb_Vert::source =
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

#if EXT_GL_NV_gpu_shader5 == 1 || EXT_GL_AMD_gpu_shader_int64 == 1
#define EXP_TYPE uint64_t
#else
#define EXP_TYPE uint
#endif

#if useUshape == 0
in inTshape shape;
uniform EXP_TYPE shape_ExpScale;
#endif

#if useUx == 0
in inTx x;
uniform EXP_TYPE x_ExpScale;
#endif

#if useUx2 == 0
in inTx2 x2;
uniform EXP_TYPE x2_ExpScale;
#endif

#if useUxc == 0
in inTxc xc;
uniform EXP_TYPE xc_ExpScale;
#endif

#if useUy == 0
in inTy y;
uniform EXP_TYPE y_ExpScale;
#endif

#if useUy2 == 0
in inTy2 y2;
uniform EXP_TYPE y2_ExpScale;
#endif

#if useUyc == 0
in inTyc yc;
uniform EXP_TYPE yc_ExpScale;
#endif

#if useUwidth == 0
in inTwidth width;
uniform EXP_TYPE width_ExpScale;
#endif

#if useUheight == 0
in inTheight height;
uniform EXP_TYPE height_ExpScale;
#endif

#define doFill <doFill>
#define doStroke <doStroke>
#if doFill == 1
#define useUfillColor <useUfillColor>
#define inTfillColor <inTfillColorType>
#define inTfillColorEnum <inTfillColorEnum>
#define outTfillColor <outTfillColorType>
#define outTfillColorEnum <outTfillColorEnum>
#if useUfillColor == 0
in inTfillColor fillColor;
uniform EXP_TYPE fillColor_ExpScale;
#endif
#endif // doFill

#if doStroke == 1
#define useUstrokeColor <useUstrokeColor>
#define inTstrokeColor <inTstrokeColorType>
#define inTstrokeColorEnum <inTstrokeColorEnum>
#define outTstrokeColor <outTstrokeColorType>
#define outTstrokeColorEnum <outTstrokeColorEnum>
#if useUstrokeColor == 0
in inTstrokeColor strokeColor;
uniform EXP_TYPE strokeColor_ExpScale;
#endif

#define useUstrokeWidth <useUstrokeWidth>
#define inTstrokeWidth <inTstrokeWidthType>
#define inTstrokeWidthEnum <inTstrokeWidthEnum>
#define outTstrokeWidth <outTstrokeWidthType>
#define outTstrokeWidthEnum <outTstrokeWidthEnum>
#if useUstrokeWidth == 0
in inTstrokeWidth strokeWidth;
uniform EXP_TYPE strokeWidth_ExpScale;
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
uniform EXP_TYPE miterLimit_ExpScale;
#endif
#endif // doStroke

#if useUid == 0
in inTid id;
#endif

#if useKey == 1
#if useUkey == 0
in inTkey key;
uniform inTkey invalidKey;
#endif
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

// TODO(croot): create a set of color utility functions that
// can be added #include -- need to create the utility functions
// and create an ability to #include utilities
subroutine vec4 TransformColorToRGBSubroutine(in vec4);
subroutine uniform TransformColorToRGBSubroutine transformColorToRGB;
subroutine(TransformColorToRGBSubroutine) vec4 transformRGBtoRGB(in vec4 incolorRGB) {
  return incolorRGB;
}

subroutine(TransformColorToRGBSubroutine) vec4 transformHSLtoRGB(in vec4 incolorHSL) {
  float h = mod(incolorHSL[0], 360.0), s = incolorHSL[1], l = incolorHSL[2];
  if (h < 0) {
    h += 360.0;
  }
  float r = 0, g = 0, b = 0;
  float C = s * (1 - abs(2 * l - 1));
  float X = C * (1 - abs(mod(h / 60.0, 2.0) - 1));
  float m = l - C / 2.0;

  int huecat = int(h / 60.0);
  if (huecat == 0) {
    r = C;
    g = X;
  } else if (huecat == 1) {
    r = X;
    g = C;
  } else if (huecat == 2) {
    g = C;
    b = X;
  } else if (huecat == 3) {
    g = X;
    b = C;
  } else if (huecat == 4) {
    r = X;
    b = C;
  } else {
    r = C;
    b = X;
  }

  return vec4(r + m, g + m, b + m, incolorHSL[3]);
}

const float Kn = 18,
Xn = 0.950470,  // D65 standard referent
Yn = 1, Zn = 1.088830,
t0 = 4.0 / 29.0, t1 = 6.0 / 29.0,
t2 = 3.0 * pow(6.0 / 29.0, 2.0),
t3 = pow(6.0 / 29.0, 3.0);

float xyz2rgb(in float xyzchannel) {
  return (xyzchannel <= 0.0031308 ? 12.92 * xyzchannel : 1.055 * pow(xyzchannel, 1 / 2.4) - 0.055);
}

float lab2xyz(in float labchannel) {
  return (labchannel > t1 ? labchannel * labchannel * labchannel : t2 * (labchannel - t0));
}

subroutine(TransformColorToRGBSubroutine) vec4 transformLABtoRGB(in vec4 incolorLAB) {
  float y = (incolorLAB[0] + 16.0) / 116.0, x = isnan(incolorLAB[1]) ? y : y + incolorLAB[1] / 500.0,
  z = isnan(incolorLAB[2]) ? y : y - incolorLAB[2] / 200.0;
  y = Yn * lab2xyz(y);
  x = Xn * lab2xyz(x);
  z = Zn * lab2xyz(z);
  return vec4(xyz2rgb(3.2404542 * x - 1.5371385 * y - 0.4985314 * z),  // D65 -> sRGB
  xyz2rgb(-0.9692660 * x + 1.8760108 * y + 0.0415560 * z),
  xyz2rgb(0.0556434 * x - 0.2040259 * y + 1.0572252 * z),
  incolorLAB.a);
}

subroutine(TransformColorToRGBSubroutine) vec4 transformHCLtoRGB(in vec4 incolorHCL) {
  float h = radians(incolorHCL[0]);
  return transformLABtoRGB(vec4(incolorHCL[2], cos(h) * incolorHCL[1], sin(h) * incolorHCL[1],
  incolorHCL[3]));
}

uint packRGBAColor(in vec4 incolorRGBA) {
// TODO(croot): would any color channels be < 0 or > 1 here?
// If so, need to clamp
  return (uint(incolorRGBA.r * 255.0) << 24 | uint(incolorRGBA.g * 255.0) << 16 | uint(incolorRGBA.b * 255.0) << 8 | uint(incolorRGBA.a * 255.0));
}

subroutine vec4 UnpackColorSubroutine(in uint);
subroutine uniform UnpackColorSubroutine unpackColor;
subroutine(UnpackColorSubroutine) vec4 unpackRGBAColor(in uint incolorRGBA) {
  vec4 color;
  color.r = float((incolorRGBA >> 24) & 0xFF) / 255.0;
  color.g = float((incolorRGBA >> 16) & 0xFF) / 255.0;
  color.b = float((incolorRGBA >> 8) & 0xFF) / 255.0;
  color.a = float(incolorRGBA & 0xFF) / 255.0;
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

#if doFill == 1
outTfillColor getfillColor(in inTfillColor fillColor) {
#if (inTfillColorEnum == INT || inTfillColorEnum == UNSIGNED_INT) && outTfillColorEnum == FLOAT_VEC4
  return unpackColor(fillColor);
#elif inTfillColorEnum == INT64_NV || inTfillColorEnum == UNSIGNED_INT64_NV
  return unpackColor(uint(fillColor));
#else
  return fillColor;
#endif
}
#endif // doFill

#if doStroke == 1
outTstrokeColor getstrokeColor(in inTstrokeColor strokeColor) {
#if (inTstrokeColorEnum == INT || inTstrokeColorEnum == UNSIGNED_INT) && outTstrokeColorEnum == FLOAT_VEC4
  return unpackColor(strokeColor);
#elif inTstrokeColorEnum == INT64_NV || inTstrokeColorEnum == UNSIGNED_INT64_NV
  return unpackColor(uint(strokeColor));
#else
  return strokeColor;
#endif
}

outTstrokeWidth getstrokeWidth(in inTstrokeWidth strokeWidth) {
#if inTstrokeWidthEnum == outTstrokeWidthEnum
  return strokeWidth;
#else
  return outTstrokeWidth(strokeWidth);
#endif
}

outTmiterLimit getmiterLimit(in inTmiterLimit miterLimit) {
#if inTmiterLimitEnum == outTmiterLimitEnum
  return miterLimit;
#else
  return outTmiterLimit(miterLimit);
#endif
}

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
  return vec2((x + 1) * (float(viewport.width) / 2.0) + viewport.x, (y + 1) * (float(viewport.height) / 2.0) +
  viewport.y);
}
#endif // doStroke

////////////////////////////////////////////////////////////////
/**
  * Non-interpolated shader outputs.
*/
#define computeX <computeX>
#define computeY <computeY>
#define computeWidth <computeWidth>
#define computeHeight <computeHeight>

#if useUshape == 0
out uint fShape;
#endif
#if (useUx == 0 && computeX == 0) || (useUx2 == 0 && computeX == 1) || (useUxc == 0 && computeX == 2)
out float fX;
#endif
#if (useUy == 0 && computeY == 0) || (useUy2 == 0 && computeY == 1) || (useUyc == 0 && computeY == 2)
out float fY;
#endif
#if (useUwidth == 0 && computeWidth == 0) || (useUx2 == 0 && computeWidth == 1)
out float fWidth
#endif
#if (useUheight == 0 && computeHeight == 0) || (useUy2 == 0 && computeHeight == 1)
out float fHeight
#endif
#if useUid == 0
out inTid fId;
#endif
#if doFill == 1
#if useUfillColor == 0
out uint fFillColor;
#endif
#endif // doFill

#if doStroke == 1
#if useUstrokeColor == 0
out uint fStrokeColor;
#endif
#if useUstrokeWidth == 0
out float fStrokeWidth;
#endif
#if useUlineJoin == 0
out int fLineJoin;
#endif
#if useUmiterLimit == 0
out float fMiterLimit;
#endif
#endif // doStroke

void processEmptyVertex() {
#if useUshape == 0
  fShape = 0;
#endif
#if (useUx == 0 && computeX == 0) || (useUx2 == 0 && computeX == 1) || (useUxc == 0 && computeX == 2)
  fX = 0.0;
#endif
#if (useUy == 0 && computeY == 0) || (useUy2 == 0 && computeY == 1) || (useUyc == 0 && computeY == 2)
  fY = 0.0;
#endif
#if (useUwidth == 0 && computeWidth == 0) || (useUx2 == 0 && computeWidth == 1)
  fWidth = 0.0;
#endif
#if (useUheight == 0 && computeHeight == 0) || (useUy2 == 0 && computeHeight == 1)
  fHeight = 0.0;
#endif
#if useUid == 0
  fId = 0;
#endif
#if doFill == 1 && useUfillColor == 0
  fFillColor = 0;
#endif // doFill

#if doStroke == 1
#if useUstrokeColor == 0
  fStrokeColor = 0;
#endif
#if useUstrokeWidth == 0
  fStrokeWidth = 0;
#endif
#if useUlineJoin == 0
  fLineJoin = 0;
#endif
#if useUmiterLimit == 0
  fMiterLimit = 0;
#endif
#endif // doStroke
}

void processVertex() {
#if useUshape == 0
  fShape = uint(getshape(shape));
#endif
#if useUx == 0 && computeX == 0
  fX = float(getx(x));
#elif useUx2 == 0 && computeX == 1
  fX = float(getx2(x2));
#elif useUxc == 0 && computeX == 2
  fX = float(getxc(xc));
#endif // end fX
#if useUy == 0 && computeY == 0
  fY = float(gety(y));
#elif useUy2 == 0 && computeY == 1
  fY = float(gety2(y2));
#elif useUyc == 0 && computeY == 2
  fY = float(getyc(yc));
#endif // end fY
#if useUwidth == 0 && computeWidth == 0
  fWidth = float(getwidth(width));
#elif useUx2 == 0 && computeWidth == 1
#if useUx == 0 && computeX == 0
  fWidth = float(getx2(x2)) - fX;
//#else // use uniform x
//  fWidth = float(getx2(x2)) - getx(x);
#endif
#endif // computeWidth
#if useUheight == 0 && computeHeight == 0
  fHeight = float(getheight(height));
#elif useUy2 == 0 && computeHeight == 1
#if useUy == 0 && computeY == 0
  fHeight = float(gety2(y2)) - fY;
//#else // use uniform y
//  fHeight = float(gety2(y2)) - gety(y);
#endif
#endif // computeWidth
#if doFill == 1 && useUfillColor == 0
  fFillColor = packRGBAColor(transformColorToRGB(getfillColor(fillColor)));
#endif
#if doStroke == 1
#if useUstrokeColor == 0
  fStrokeColor = packRGBAColor(transformColorToRGB(getstrokeColor(strokeColor)));
#endif
#if useUstrokeWidth == 0
  fStrokeWidth = float(getstrokeWidth(strokeWidth));
#endif
#if useUlineJoin == 0
  fLineJoin = lineJoin;
#endif
#if useUmiterLimit == 0
  if (fLineJoin == 2) {
    fMiterLimit = float(getmiterLimit(miterLimit));
  }
#endif
#endif // doStroke == 1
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
}
)glsl";

}  // namespace QueryRenderer

#endif  // SYMBOLTEMPLATEXFB_VERT_H_
