#ifndef ORDINALSCALETEMPLATE_VERT_H_
#define ORDINALSCALETEMPLATE_VERT_H_

#include <string>

namespace QueryRenderer {
struct OrdinalScaleTemplate_vert {
  static const std::string source;
};

const std::string OrdinalScaleTemplate_vert::source = R"glsl(
    #define domainType_<name> <domainType>
    #define rangeType_<name> <rangeType>
    
    #define numDomains_<name> <numDomains>
    #define numRanges_<name> <numRanges>
    
    uniform domainType_<name> uDomains_<name>[numDomains_<name>];
    uniform domainType_<name> nullDomainVal_<name>;
    uniform rangeType_<name> uRanges_<name>[numRanges_<name>];
    uniform rangeType_<name> nullRangeVal_<name>;
    uniform rangeType_<name> uDefault_<name>;
    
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
    
    #define doAccum_OrdinalScale_<name> <doAccum>
    
    #if doAccum_OrdinalScale_<name> == 1
    flat out int accumIdx;   // the ordinal domain index for accumulations
    #endif
    
    rangeType_<name> getOrdinalScale_<name>(in domainType_<name> category) {
        int idx = -1;
        rangeType_<name> val = uDefault_<name>;
        if (isNullValFunc_<name>(category)) {
            idx = numDomains_<name> + 1;
            val = nullRangeVal_<name>;
        } else {
        #if numDomains_<name> == 1 || numRanges_<name> == 1
            if (category == uDomains_<name>[0]) {
                idx = 0;
                val = uRanges_<name>[0];
            }
        #else
            // performs a binary search so domain needs to be
            // properly sorted.
            int startIdx = 0;
            int endIdx = numDomains_<name>-1;
            int midIdx = 0;
    
            domainType_<name> midVal = domainType_<name>(0);
    
            if (category == uDomains_<name>[startIdx]) {
                idx = startIdx;
            } else if (category == uDomains_<name>[endIdx]) {
                idx = endIdx;
            } else if (category < uDomains_<name>[startIdx] || category > uDomains_<name>[endIdx]) {
                idx = -1;
            } else {
                while (true) {
                    midIdx = startIdx + ((endIdx - startIdx) / 2);
                    if (midIdx == startIdx) {
                        break;
                    } else {
                        midVal = uDomains_<name>[midIdx];
                        if (category == midVal) {
                            idx = midIdx;
                            break;
                        } else if (category > midVal) {
                            startIdx = midIdx;
                        } else if (category < midVal) {  // for some reason, just an else doesn't work here ????
                            endIdx = midIdx;
                        }
                    }
                }
            }
    
            if (idx >= 0) {
                idx = idx % numRanges_<name>;
                val = uRanges_<name>[idx];
            }
    
        #endif
        }
    
        #if doAccum_OrdinalScale_<name> == 1
            if (idx < 0) {
                idx = numDomains_<name>;
            }
            accumIdx = idx;
        #endif
    
        return val;
    }
    
    )glsl";
}  // namespace QueryRenderer

#endif  // ORDINALSCALETEMPLATE_VERT_H_
