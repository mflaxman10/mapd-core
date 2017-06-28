#ifndef ACCUMULATORSCALE_2NDPASS_FRAG_H_
#define ACCUMULATORSCALE_2NDPASS_FRAG_H_

#include <string>

namespace QueryRenderer {
struct AccumulatorScale_2ndPass_frag {
  static const std::string source;
};

const std::string AccumulatorScale_2ndPass_frag::source = R"glsl(
    #version 450 core
    
    layout(location = 0) out vec4 color;
    // layout(location = 1) out uint id;
    
    
    #define numAccumColors_<name> <numAccumColors>
    uniform vec4 inColors[numAccumColors_<name>];
    
    #define numAccumTextures_<name> <numAccumTextures>
    layout(r32ui, binding=0) uniform readonly uimage2D inTxPixelCounter[numAccumTextures_<name>];
    layout(r32ui, binding=1) uniform readonly uimage2DArray inTxArrayPixelCounter;
    
    subroutine uint GetAccumulatedCnt(uint);
    subroutine uniform GetAccumulatedCnt getAccumulatedCnt;
    subroutine(GetAccumulatedCnt) uint getTxAccumulatedCnt(uint idx) {
       return imageLoad(inTxPixelCounter[idx], ivec2(gl_FragCoord.xy)).r;
    }
    
    subroutine(GetAccumulatedCnt) uint getTxArrayAccumulatedCnt(uint idx) {
       return imageLoad(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, idx)).r;
    }
    
    subroutine vec4 AccumulatedColorFunc();
    subroutine uniform AccumulatedColorFunc getAccumulatedColor;
    
    subroutine(AccumulatedColorFunc) vec4 getMinAccumulatedColor() {
        uint idx = 0;
        uint cnt;
        vec4 finalColor = vec4(0,0,0,0);
    
        uint cnt1, cnt2;
        int minIdx = -1;
        uint minCnt = 10000000;
        for (int i = 0; i < numAccumColors_<name>; i+=2) {
            idx = i / 2;
    
            if (idx < numAccumTextures_<name>) {
                cnt = getAccumulatedCnt(idx);
                cnt1 = cnt & uint(0x000000FF);
                if (cnt1 > 0 && cnt1 < minCnt) {
                    minCnt = cnt1;
                    minIdx = i;
                }
                cnt2 = (cnt & uint(0x00FF0000)) >> 16;
                if (cnt2 > 0 && cnt2 < minCnt) {
                    minCnt = cnt2;
                    minIdx = i + 1;
                }
            }
        }
        if (minIdx >= 0) {
            finalColor = inColors[minIdx];
        }
        return finalColor;
    }
    
    subroutine(AccumulatedColorFunc) vec4 getMaxAccumulatedColor() {
        uint idx = 0;
        uint cnt;
        vec4 finalColor = vec4(0,0,0,0);
    
        uint cnt1, cnt2;
        int maxIdx = -1;
        uint maxCnt = 0;
        for (int i = 0; i < numAccumColors_<name>; i+=2) {
            idx = i / 2;
    
            if (idx < numAccumTextures_<name>) {
                cnt = getAccumulatedCnt(idx);
                cnt1 = cnt & uint(0x000000FF);
                if (cnt1 > 0 && cnt1 > maxCnt) {
                    maxCnt = cnt1;
                    maxIdx = i;
                }
                cnt2 = (cnt & uint(0x00FF0000)) >> 16;
                if (cnt2 > 0 && cnt2 > maxCnt) {
                    maxCnt = cnt2;
                    maxIdx = i + 1;
                }
            }
        }
        if (maxIdx >= 0) {
            finalColor = inColors[maxIdx];
        }
        return finalColor;
    }
    
    subroutine(AccumulatedColorFunc) vec4 getBlendAccumulatedColor() {
        uint idx = 0;
        uint cnt;
        vec4 finalColor = vec4(0,0,0,0);
    
        uint cnts[numAccumColors_<name> + (numAccumColors_<name> % 2)];
        uint totalCnt = 0;
        for (uint i = 0; i < numAccumColors_<name>; i+=2) {
            idx = i / 2;
    
            if (idx < numAccumTextures_<name>) {
                cnt = getAccumulatedCnt(idx);
                cnts[i] = cnt & uint(0x000000FF);
                cnts[i+1] = (cnt & uint(0x00FF0000)) >> 16;
                totalCnt += cnts[i] + cnts[i+1];
            }
        }
    
        float sum = float(totalCnt);
        for (uint i = 0; i < numAccumColors_<name>; i++) {
            finalColor += (float(cnts[i]) / sum) * inColors[i];
        }
        return finalColor;
    }
    
    uniform uint minDensity;
    uniform uint maxDensity;
    uniform usampler2D densityExtents;
    
    uniform float minStdDev;
    uniform float maxStdDev;
    subroutine void GetStdDevFunc(out float, out float);
    subroutine uniform GetStdDevFunc calcMeanStdDev;
    
    subroutine(GetStdDevFunc) void getEmptyMeanStdDev(out float mean, out float stddev) {
        mean = 0.0;
        stddev = 0.0;
    }
    
    subroutine(GetStdDevFunc) void getTextureMeanStdDev(out float mean, out float stddev) {
        float numPixels = float(texelFetch(densityExtents, ivec2(3, 0), 0).r);
        mean = float(texelFetch(densityExtents, ivec2(2, 0), 0).r) / numPixels;
        float variance = float(texelFetch(densityExtents, ivec2(4, 0), 0).r) / numPixels;
        stddev = sqrt(variance);
    }
    
    subroutine uint GetExtentFunc(in float, in float);
    subroutine uniform GetExtentFunc getMinDensity;
    subroutine uniform GetExtentFunc getMaxDensity;
    
    subroutine(GetExtentFunc) uint getUniformMinDensity(in float mean, in float stddev) {
        return minDensity;
    }
    
    subroutine(GetExtentFunc) uint getTextureMinDensity(in float mean, in float stddev) {
        return texelFetch(densityExtents, ivec2(0, 0), 0).r;
    }
    
    subroutine(GetExtentFunc) uint getStdDevMinDensity(in float mean, in float stddev) {
        uint min = texelFetch(densityExtents, ivec2(0, 0), 0).r;
        return uint(max(floor(mean - minStdDev*stddev), float(min)));
    }
    
    subroutine(GetExtentFunc) uint getUniformMaxDensity(in float mean, in float stddev) {
        return maxDensity;
    }
    
    subroutine(GetExtentFunc) uint getTextureMaxDensity(in float mean, in float stddev) {
        return texelFetch(densityExtents, ivec2(1, 0), 0).r;
    }
    
    subroutine(GetExtentFunc) uint getStdDevMaxDensity(in float mean, in float stddev) {
        uint max = texelFetch(densityExtents, ivec2(1, 0), 0).r;
        return uint(min(ceil(mean + maxStdDev*stddev), float(max)));
    }
    
    vec4 getDensityColor(double pct) {
        return float(pct)*inColors[0];
    }
    
    subroutine(AccumulatedColorFunc) vec4 getDensityAccumulatedColor() {
        uint totalCnt = 0;
    
        // there should only be 1 counter texture for density accumulation
        totalCnt = getAccumulatedCnt(0);
        if (totalCnt == 0) {
            return vec4(0,0,0,0);
        }
        float mean, stddev;
        calcMeanStdDev(mean, stddev);
        uint myMinDensity = getMinDensity(mean, stddev);
        uint myMaxDensity = getMaxDensity(mean, stddev);
    // NOTE: had to convert totalCnt and myMinDensity to floats/doubles before the first subtraction
    // to care for the case when totalCnt < myMinDensity (if we cast after the subtraction, we'd get a huge number).
    // However, there's no need to do that in the myMaxDensity-myMinDensity case as max should always be >= min.
        domainType_<name>_ACCUMULATION pct = (domainType_<name>_ACCUMULATION(totalCnt) - 
    domainType_<name>_ACCUMULATION(myMinDensity)) / 
    domainType_<name>_ACCUMULATION(myMaxDensity - myMinDensity);
        return getDensityColor(pct);
    }
    // uniform usampler2DMS idSampler;
    
    void main() {
        color = getAccumulatedColor();
        // make sure output color is premultiplied
        color.rgb *= color.a;
    //    id = texelFetch(idSampler, ivec2(gl_FragCoord.xy), 0).r;
    }
    
    )glsl";

}  // namespace QueryRenderer

#endif  // ACCUMULATORSCALE_2NDPASS_FRAG_H_
