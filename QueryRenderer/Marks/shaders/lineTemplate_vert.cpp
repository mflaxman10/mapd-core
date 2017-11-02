#include "lineTemplate_vert.h"

namespace QueryRenderer {
const std::string LineTemplate_Vert::source = R"glsl(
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

#define inTid <inTidType>
#define inTidEnum <inTidEnum>
#define usePerVertId <usePerVertId>
#define useUid <useUid>
#if useUid == 1
uniform inTid id;
#elif usePerVertId == 1 || useSSBO == 0
in inTid id;
#endif

#if EXT_GL_NV_gpu_shader5 == 1 || EXT_GL_AMD_gpu_shader_int64 == 1 || EXT_GL_ARB_gpu_shader5 == 1
#define EXP_TYPE uint64_t
#else
#define EXP_TYPE uint
#endif

uniform mat3x2 uViewProjMatrix;
uniform uint totalNumItems;
    
in inTx x;
uniform EXP_TYPE x_ExpScale;
in inTy y;
uniform EXP_TYPE y_ExpScale;

#define usePerVertColor <usePerVertColor>
#define useUstrokeColor <useUstrokeColor>
#define inTstrokeColor <inTstrokeColorType>
#define inTstrokeColorEnum <inTstrokeColorEnum>
#define outTstrokeColor <outTstrokeColorType>
#define outTstrokeColorEnum <outTstrokeColorEnum>
#if useUstrokeColor == 1
uniform inTstrokeColor strokeColor;
#elif usePerVertColor == 1 || useSSBO == 0
in inTstrokeColor strokeColor;
#endif
uniform EXP_TYPE strokeColor_ExpScale;
    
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

#define usePerVertWidth <usePerVertWidth>
#define useUstrokeWidth <useUstrokeWidth>
#define inTstrokeWidth <inTstrokeWidthType>
#define inTstrokeWidthEnum <inTstrokeWidthEnum>
#define outTstrokeWidth <outTstrokeWidthType>
#define outTstrokeWidthEnum <outTstrokeWidthEnum>
#if useUstrokeWidth == 1
    uniform inTstrokeWidth strokeWidth;
#elif usePerVertWidth == 1 || useSSBO == 0
    in inTstrokeWidth strokeWidth;
#endif
uniform EXP_TYPE strokeWidth_ExpScale;

#define usePerVertStrokeOpacity <usePerVertStrokeOpacity>
#define useUstrokeOpacity <useUstrokeOpacity>
#define inTstrokeOpacity <inTstrokeOpacityType>
#define inTstrokeOpacityEnum <inTstrokeOpacityEnum>
#define outTstrokeOpacity <outTstrokeOpacityType>
#define outTstrokeOpacityEnum <outTstrokeOpacityEnum>
#if useUstrokeOpacity == 1
    uniform inTstrokeOpacity strokeOpacity;
#elif usePerVertStrokeOpacity == 1 || useSSBO == 0
    in inTstrokeOpacity strokeOpacity;
#endif
uniform EXP_TYPE strokeOpacity_ExpScale;
    

#define useUlineJoin <useUlineJoin>
#if useUlineJoin == 1
    uniform int lineJoin;
#elif useSSBO == 0
    in int lineJoin;
#endif

#define inTmiterLimit <inTmiterLimitType>
#define outTmiterLimit <outTmiterLimitType>
#define useUmiterLimit <useUmiterLimit>
#if useUmiterLimit == 1
    uniform inTmiterLimit miterLimit;
#elif useSSBO == 0
    in inTmiterLimit miterLimit;
#endif
uniform EXP_TYPE miterLimit_ExpScale;

#if useSSBO == 1
<lineData>
uniform int uSSBOIndexBase;
#endif

// TODO(croot): create general conversion utilities somewhere
// that can be added via #include
double convertDecimalToDouble(in int64_t val, in EXP_TYPE scale) {
    return double(val) / double(scale);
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
    return transformLABtoRGB(vec4(incolorHCL[2], cos(h) * incolorHCL[1], sin(h) * incolorHCL[1], incolorHCL[3]));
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

outTstrokeColor getstrokeColor(in inTstrokeColor strokeColor) {
#if (inTstrokeColorEnum == INT || inTstrokeColorEnum == UNSIGNED_INT) && outTstrokeColorEnum == FLOAT_VEC4
    return unpackColor(strokeColor);
#elif inTstrokeColorEnum == INT64_NV || inTstrokeColorEnum == UNSIGNED_INT64_NV
    return unpackColor(uint(strokeColor));
#else
    return strokeColor;
#endif
}

outTopacity getopacity(in inTopacity opacity) {
#if inTopacityEnum == outTopacityEnum
    return opacity;
#else
    return outTopacity(opacity);
#endif
}
    
outTstrokeWidth getstrokeWidth(in inTstrokeWidth strokeWidth) {
#if inTstrokeWidthEnum == outTstrokeWidthEnum
    return strokeWidth;
#else
    return outTstrokeWidth(strokeWidth);
#endif
}

outTstrokeOpacity getstrokeOpacity(in inTstrokeOpacity strokeOpacity) {
#if inTstrokeOpacityEnum == outTstrokeOpacityEnum
    return strokeOpacity;
#else
    return outTstrokeOpacity(strokeOpacity);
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

// Projection functions use the viewport data, so they need to be declared after the viewport uniform
outTx projectx(in outTx x) {
  return x;
}

outTy projecty(in outTy y) {
  return y;
}

vec2 NDCtoScreen(in float x, in float y) {
    return vec2((x + 1) * (float(viewport.width) / 2.0) + viewport.x, (y + 1) * (float(viewport.height) / 2.0) + viewport.y);
}

// TODO(scb): can I merge opacity and stroke opacity?
    
out inTid gId;
out float gOpacity;
out vec4 gColor;
out float gStrokeWidth;
out float gStrokeOpacity;
out int gLineJoin;
out float gMiterLimit;

void main() {
#if useSSBO == 1
    int iSSBOIndex = gl_DrawIDARB + uSSBOIndexBase;
    gl_Position = vec4(NDCtoScreen(float(projectx(getx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0], 
                  float(projecty(gety(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1]), 
                  max(-1.0, min(2.0 * float(iSSBOIndex / float(totalNumItems)) - 1.0, 1.0)), 1.0);
#else
    gl_Position = vec4(NDCtoScreen(float(projectx(getx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0], 
                  float(projecty(gety(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1]), 0.5, 1.0);
#endif

#if useSSBO == 1 && usePerVertId == 0 && useUid == 0
    gId = lineData[iSSBOIndex].<id> + 1;
#else
    gId = id + 1;
#endif

#if useSSBO == 1 && usePerVertColor == 0 && useUstrokeColor == 0
    gColor = transformColorToRGB(getstrokeColor(lineData[iSSBOIndex].<strokeColor>));
#else
    gColor = transformColorToRGB(getstrokeColor(strokeColor));
#endif
    
#if useSSBO == 1 && usePerVertOpacity == 0 && useUopacity == 0
    gOpacity = float(getopacity(lineData[iSSBOIndex].<opacity>));
#else
    gOpacity = float(getopacity(opacity));
#endif

#if useSSBO == 1 && usePerVertWidth == 0 && useUstrokeWidth == 0
    gStrokeWidth = float(getstrokeWidth(lineData[iSSBOIndex].<strokeWidth>));
#else
    gStrokeWidth = float(getstrokeWidth(strokeWidth));
#endif
    
#if useSSBO == 1 && usePerVertStrokeOpacity == 0 && useUstrokeOpacity == 0
    gStrokeOpacity = float(getstrokeOpacity(lineData[iSSBOIndex].<strokeOpacity>));
#else
    gStrokeOpacity = float(getstrokeOpacity(strokeOpacity));
#endif

#if useSSBO == 1 && useUlineJoin == 0
    gLineJoin = lineData[iSSBOIndex].<lineJoin>;
#else
    gLineJoin = lineJoin;
#endif
    if (gLineJoin == 2) {
#if useSSBO == 1 && useUmiterLimit == 0
    gMiterLimit = float(getmiterLimit(lineData[iSSBOIndex].<miterLimit>));
#else
    gMiterLimit = float(getmiterLimit(miterLimit));
#endif
    }
}
)glsl";

}  // namespace QueryRenderer
