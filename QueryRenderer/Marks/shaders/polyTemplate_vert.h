#ifndef POLYTEMPLATE_VERT_H_
#define POLYTEMPLATE_VERT_H_

#include <string>

namespace QueryRenderer {
struct PolyTemplate_Vert {
  static const std::string source;
};

const std::string PolyTemplate_Vert::source =
    R"glsl(
#version 450 core
#extension GL_ARB_shader_draw_parameters : require

#define inTx <inTxType>
#define inTxEnum <inTxEnum>
#define outTx <outTxType>
#define outTxEnum <outTxEnum>

#define inTy <inTyType>
#define inTyEnum <inTyEnum>
#define outTy <outTyType>
#define outTyEnum <outTyEnum>

#define useUid <useUid>
#define inTid <inTidType>
#define inTidEnum <inTidEnum>

#if EXT_GL_NV_gpu_shader5 == 1 || EXT_GL_AMD_gpu_shader_int64 == 1 || EXT_GL_ARB_gpu_shader5 == 1
#define EXP_TYPE uint64_t
#else
#define EXP_TYPE uint
#endif

uniform uint totalNumPolys;
uniform mat3x2 uViewProjMatrix;

in inTx x;
uniform EXP_TYPE x_ExpScale;
in inTy y;
uniform EXP_TYPE y_ExpScale;

#if useUid == 1
uniform inTid id;
#endif

#define usePerVertColor <usePerVertColor>
#define useUfillColor <useUfillColor>
#define inTfillColor <inTfillColorType>
#define inTfillColorEnum <inTfillColorEnum>
#define outTfillColor <outTfillColorType>
#define outTfillColorEnum <outTfillColorEnum>
#if useUfillColor == 1
uniform inTfillColor fillColor;
#elif usePerVertColor == 1
in inTfillColor fillColor;
#endif
uniform EXP_TYPE fillColor_ExpScale;

#define usePerVertOpacity <usePerVertOpacity>
#define useUopacity <useUopacity>
#define inTopacity <inTopacityType>
#define inTopacityEnum <inTopacityEnum>
#define outTopacity <outTopacityType>
#define outTopacityEnum <outTopacityEnum>
#if useUopacity == 1
    uniform inTopacity opacity;
#elif usePerVertOpacity == 1 || useSSBO == 0
    in inTopacity opacity;
#endif
uniform EXP_TYPE opacity_ExpScale;

#define usePerVertFillOpacity <usePerVertFillOpacity>
#define useUfillOpacity <useUfillOpacity>
#define inTfillOpacity <inTfillOpacityType>
#define inTfillOpacityEnum <inTfillOpacityEnum>
#define outTfillOpacity <outTfillOpacityType>
#define outTfillOpacityEnum <outTfillOpacityEnum>
#if useUfillOpacity == 1
    uniform inTfillOpacity fillOpacity;
#elif usePerVertOpacity == 1 || useSSBO == 0
    in inTfillOpacity fillOpacity;
#endif
uniform EXP_TYPE fillOpacity_ExpScale;
    
#define useSSBO <useSSBO>
#if useSSBO == 1
<polyData>
uniform int uSSBOIndexBase;
#endif

// TODO(croot): create general conversion utilities somewhere
// that can be added via #include
double convertDecimalToDouble(in int64_t val, in EXP_TYPE scale) {
    return double(val) / double(scale);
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

outTx projectx(in outTx x) {
  return x;
}

outTy projecty(in outTy y) {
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

outTfillColor getfillColor(in inTfillColor fillColor) {
#if (inTfillColorEnum == INT || inTfillColorEnum == UNSIGNED_INT) && outTfillColorEnum == FLOAT_VEC4
    return unpackColor(fillColor);
#elif inTfillColorEnum == INT64_NV || inTfillColorEnum == UNSIGNED_INT64_NV
    return unpackColor(uint(fillColor));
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
  gl_Position = vec4(float(projectx(getx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0], 
    float(projecty(gety(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1], 
    max(-1.0, min(2.0 * float(iSSBOIndex) / float(totalNumPolys) - 1.0, 1.0)), 1.0);
#else
  gl_Position = vec4(float(projectx(getx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0], 
    float(projecty(gety(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1], 0.5, 1.0);
#endif

  #if usePerVertColor == 1 || useUfillColor == 1
  fColor = transformColorToRGB(getfillColor(fillColor));
  #elif useSSBO == 1
  fColor = transformColorToRGB(getfillColor(polyData[iSSBOIndex].<fillColor>));
  #endif

  #if useSSBO == 1 && usePerVertOpacity == 0 && useUopacity == 0
  fOpacity = float(getopacity(polyData[gl_DrawIDARB].<opacity>));
  #else
  fOpacity = float(getopacity(opacity));
  #endif
  
  #if useSSBO == 1 && usePerVertFillOpacity == 0 && useUfillOpacity == 0
  fFillOpacity = float(getfillOpacity(polyData[gl_DrawIDARB].<fillOpacity>));
  #else
  fFillOpacity = float(getfillOpacity(fillOpacity));
  #endif
    
  // ids from queries go from 0 to numrows-1, but since we're storing
  // the ids as unsigned ints, and there isn't a way to specify the
  // clear value for secondary buffers, we need to account for that
  // offset here
  #if useUid == 1
  fPrimitiveId = id + 1;
  #elif useSSBO == 1
  fPrimitiveId = polyData[iSSBOIndex].<id> + 1;
  #endif
}
)glsl";

}  // namespace QueryRenderer

#endif  // POLYTEMPLATE_VERT_H_
