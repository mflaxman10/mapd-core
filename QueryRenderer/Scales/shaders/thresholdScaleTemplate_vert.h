#ifndef THRESHOLDSCALETEMPLATE_VERT_H_
#define THRESHOLDSCALETEMPLATE_VERT_H_

#include <string>

namespace QueryRenderer {
struct ThresholdScaleTemplate_vert {
  static const std::string source;
};

const std::string ThresholdScaleTemplate_vert::source = R"glsl(
    #define domainType_<name> <domainType>
    #define rangeType_<name> <rangeType>
    
    #define numRanges_<name> <numRanges>
    #define numDomains_<name> <numDomains>
    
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
    
    #define doAccum_ThresholdScale_<name> <doAccum>
    
    #if doAccum_ThresholdScale_<name> == 1
    flat out int accumIdx;   // the ordinal domain index for accumulations
    #endif
    
    rangeType_<name> getThresholdScale_<name>(in domainType_<name> category) {
         int idx = -1;
         rangeType_<name> val = rangeType_<name>(0);
         if (isNullValFunc_<name>(category)) {
             idx = numRanges_<name>;
             val = nullRangeVal_<name>;
         } else {
             for(int i=0; i<numDomains_<name>; i++) {
                 if(category < uDomains_<name>[i]) {
                   idx = i;
                   break;
                 }
             }
             if (idx < 0) {
               idx = numRanges_<name> - 1;
             }
             val = uRanges_<name>[idx];
        }
        #if doAccum_ThresholdScale_<name> == 1
            accumIdx = idx;
            return vec4(0,0,0,0);
        #else
            return val;
        #endif
    }
    
    )glsl";
    
}  // namespace QueryRenderer

#endif  // THRESHOLDSCALETEMPLATE_VERT_H_
