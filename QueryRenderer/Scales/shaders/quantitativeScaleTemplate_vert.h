#ifndef QUANTITATIVESCALETEMPLATE_VERT_H_
#define QUANTITATIVESCALETEMPLATE_VERT_H_

#include <string>
#include <Rendering/Renderer/GL/TypeGL.h>

namespace QueryRenderer {
struct QuantitativeScaleTemplate_vert {
  static const std::string source;
};

// Before using this shader source, it should be prepended by
// the string that is returned from
// ::Rendering::GL::BaseTypeGL::getTypeDefinesMacroForShader()
// That can't be done here as GL hasn't been initialized yet
// and it can only be used after GL is initialized.
const std::string QuantitativeScaleTemplate_vert::source = R"glsl(
    #define domainType_<name> <domainType>
    #define domainTypeEnum_<name> <domainTypeEnum>
    #define rangeType_<name> <rangeType>
    #define rangeTypeEnum_<name> <rangeTypeEnum>
    
    #define numDomains_<name> <numDomains>
    #define numRanges_<name> <numRanges>
    #define useClamp_<name> <useClamp>
    
    uniform domainType_<name> uDomains_<name>[numDomains_<name>];
    uniform domainType_<name> nullDomainVal_<name>;
    uniform rangeType_<name> uRanges_<name>[numRanges_<name>];
    uniform rangeType_<name> nullRangeVal_<name>;
    
    subroutine bool IsNullValSubroutine_<name>(in domainType_<name>);
    subroutine uniform IsNullValSubroutine_<name> isNullValFunc_<name>;
    subroutine(IsNullValSubroutine_<name>) bool isNullValPassThru_<name>(in domainType_<name> val) {
        return false;
    }
    
    subroutine(IsNullValSubroutine_<name>) bool isNullVal_<name>(in domainType_<name> val) {
        if (val == nullDomainVal_<name>) {
            return true;
        }
        return false;
    }
    
    #define doAccum_QuantitativeScale_<name> <doAccum>
    
    #if doAccum_QuantitativeScale_<name> == 1
    flat out int accumIdx;   // the ordinal domain index for accumulations
    #endif
    
    subroutine domainType_<name> QuantTransformFunc_<name>(in domainType_<name>);
    subroutine uniform QuantTransformFunc_<name> quantTransform_<name>;
    
    subroutine(QuantTransformFunc_<name>) domainType_<name> passThruTransform_<name>(in domainType_<name> val) {
        return val;
    }
    
    subroutine(QuantTransformFunc_<name>) domainType_<name> logTransform_<name>(in domainType_<name> val) {
        return domainType_<name>(log(float(val)));
    }
    
    uniform float uExponent_<name>;
    subroutine(QuantTransformFunc_<name>) domainType_<name> powTransform_<name>(in domainType_<name> val) {
        return domainType_<name>(pow(float(val), uExponent_<name>));
    }
    
    subroutine(QuantTransformFunc_<name>) domainType_<name> sqrtTransform_<name>(in domainType_<name> val) {
    #if domainTypeEnum_<name> == DOUBLE
        return sqrt(val);
    #elif domainTypeEnum_<name> == UNSIGNED_INT64_NV || domainTypeEnum_<name> == INT64_NV
        return domainType_<name>(sqrt(double(val)));
    #else
        return domainType_<name>(sqrt(float(val)));
    #endif
    }
    
    subroutine rangeType_<name> QuantInterpFunc_<name>(
        in rangeType_<name>,
        in rangeType_<name>,
    #if domainTypeEnum_<name> == DOUBLE || domainTypeEnum_<name> == UNSIGNED_INT64_NV || domainTypeEnum_<name> == INT64_NV
        in double);
    #else
        in float);
    #endif
    subroutine uniform QuantInterpFunc_<name> quantInterp_<name>;
    subroutine(QuantInterpFunc_<name>) rangeType_<name> defaultInterp_<name>(
        in rangeType_<name> v1,
        in rangeType_<name> v2,
    #if domainTypeEnum_<name> == DOUBLE || domainTypeEnum_<name> == UNSIGNED_INT64_NV || domainTypeEnum_<name> == INT64_NV
        in double t) {
    #else
        in float t) {
    #endif
    
      #if domainTypeEnum_<name> == DOUBLE || domainTypeEnum_<name> == UNSIGNED_INT64_NV || domainTypeEnum_<name> == INT64_NV
        #if rangeTypeEnum_<name> == DOUBLE || rangeTypeEnum_<name> == DOUBLE_VEC2 || rangeTypeEnum_<name> == DOUBLE_VEC3 || rangeTypeEnum_<name> == DOUBLE_VEC4
          return mix(v1, v2, t);
        #else
          return mix(v1, v2, float(t));
        #endif
      #else
          return mix(v1, v2, t);
      #endif // if domainTypeEnum_<name> == DOUBLE
    }
    
    subroutine(QuantInterpFunc_<name>) rangeType_<name> colorInterpHslHcl_<name>(
        in rangeType_<name> v1,
        in rangeType_<name> v2,
    #if domainTypeEnum_<name> == DOUBLE || domainTypeEnum_<name> == UNSIGNED_INT64_NV || domainTypeEnum_<name> == INT64_NV
        in double t) {
    #else
        in float t) {
    #endif
      #if rangeTypeEnum_<name> == FLOAT_VEC4
        if (abs(v1[0] - v2[0]) > 180.0) {
            if (v1[0] < v2[0]) {
                v1[0] += 360.0;
            } else {
                v2[0] += 360.0;
            }
        }
      #endif
        return defaultInterp_<name>(v1, v2, t);
    }
    
    subroutine(QuantInterpFunc_<name>) rangeType_<name> colorInterpHslHclLong_<name>(
        in rangeType_<name> v1,
        in rangeType_<name> v2,
    #if domainTypeEnum_<name> == DOUBLE || domainTypeEnum_<name> == UNSIGNED_INT64_NV || domainTypeEnum_<name> == INT64_NV
        in double t) {
    #else
        in float t) {
    #endif
    #if rangeTypeEnum_<name> == FLOAT_VEC4
        float absval = abs(v1[0] - v2[0]);
        if (absval > 0 && absval < 180.0) {
            if (v1[0] < v2[0]) {
                v2[0] += 360.0;
            } else {
                v1[0] += 360.0;
            }
        }
    #endif
        return defaultInterp_<name>(v1, v2, t);
    }
    
    rangeType_<name> getQuantitativeScale_<name>(in domainType_<name> domainVal) {
        domainType_<name> val1;
        domainType_<name> val2;
        int idx1, idx2;
    
        #if doAccum_QuantitativeScale_<name> == 1
            accumIdx = 0;
            return uRanges_<name>[accumIdx];
        #else
            if (isNullValFunc_<name>(domainVal)) {
                return nullRangeVal_<name>;
            }

            domainType_<name> transformedVal = quantTransform_<name>(domainVal);
            #if numDomains_<name> == 1 || numRanges_<name> == 1
                idx1 = 0;
                idx2 = 0;
                val1 = uDomains_<name>[0];
                val2 = uDomains_<name>[0];
            #elif numDomains_<name> == 2 || numRanges_<name> == 2
                idx1 = 0;
                idx2 = 1;
                val1 = uDomains_<name>[0];
                val2 = uDomains_<name>[1];
            #else
                int startIdx = 0;
                int endIdx = numDomains_<name> - 1;
                domainType_<name> midVal;

                if (transformedVal <= uDomains_<name>[startIdx]) {
                    idx1 = startIdx;
                    idx2 = startIdx+1;
                } else if (transformedVal >= uDomains_<name>[endIdx]) {
                    idx1 = endIdx-1;
                    idx2 = endIdx;
                } else {
                    while (true) {
                        int midIdx = startIdx + (endIdx - startIdx) / 2;
                        if (midIdx == startIdx) {
                            if (transformedVal == uDomains_<name>[midIdx-1]) {
                                idx1 = midIdx - 1;
                                idx2 = midIdx;
                            } else {
                                idx1 = midIdx;
                                idx2 = endIdx;
                            }
                            break;
                        } else {
                            midVal = uDomains_<name>[midIdx];
                            if (transformedVal == midVal) {
                                if (midVal == uDomains_<name>[midIdx-1]) {
                                    idx1 = midIdx - 1;
                                    idx2 = midIdx;
                                } else {
                                    idx1 = midIdx;
                                    idx2 = midIdx+1;
                                }
                                break;
                            } else if (transformedVal > midVal) {
                                startIdx = midIdx;
                            } else {
                                endIdx = midIdx;
                            }
                        }
                    }
                }

                val1 = uDomains_<name>[idx1];
                val2 = uDomains_<name>[idx2];
            #endif
    
            #if domainTypeEnum_<name> == DOUBLE
                double t = (transformedVal - val1) / (val2 - val1);
            #elif domainTypeEnum_<name> == INT64_NV
                double t = double(transformedVal - val1) / double(val2 - val1);
            #elif domainTypeEnum_<name> == UNSIGNED_INT64_NV
                double num;
                if (transformedVal < val1) {
                    num = -1 * double(val1 - transformedVal);
                } else {
                    num = double(transformedVal - val1);
                }
                double t = num / double(val2 - val1);
            #else
                float t = (float(transformedVal) - float(val1)) / (float(val2) - float(val1));
            #endif
            if (isnan(t)) {
                t = 0.5;
            }
    
            #if useClamp_<name> == 1
                t = clamp(t, 0.0, 1.0);
            #endif
    
            return quantInterp_<name>(uRanges_<name>[idx1], uRanges_<name>[idx2], t);
        #endif // doAccum_QuantitativeScale_<name>
    }
    
    )glsl";

}  // namespace QueryRenderer

#endif  // QUANTITATIVESCALETEMPLATE_VERT_H_
