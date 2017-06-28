#ifndef QUANTIZESCALETEMPLATE_VERT_H_
#define QUANTIZESCALETEMPLATE_VERT_H_

#include <string>

namespace QueryRenderer {
struct QuantizeScaleTemplate_vert {
  static const std::string source;
};

const std::string QuantizeScaleTemplate_vert::source = R"glsl(
    #define domainType_<name> <domainType>
    #define rangeType_<name> <rangeType>
    
    #define numRanges_<name> <numRanges>
    
    uniform double quantizeDiff;
    uniform domainType_<name> uDomains_<name>[2];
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
    
    #define doAccum_QuantizeScale_<name> <doAccum>
    
    #if doAccum_QuantizeScale_<name> == 1
    flat out int accumIdx;   // the ordinal domain index for accumulations
    #endif
    
    // TODO(croot): right now, if the quantize scale is a density
    // accumulation, we still find the index via the following math
    // unnecessarily. The better approach is to make a subroutine
    // or an additional #if/#else ... but that will take a little
    // bit of work. Right now (as of 07/15/16) I'm changing
    // accumulatorScale_1stPass_frag.h to automatically set the
    // accumulator texture index to 0 rather than using 'accumTx'
    rangeType_<name> getQuantizeScale_<name>(in domainType_<name> category) {
        int idx = -1;
        rangeType_<name> val = rangeType_<name>(0);
        if (isNullValFunc_<name>(category)) {
            idx = numRanges_<name>;
            val = nullRangeVal_<name>;
        } else {
    
          double diff;
          if (uDomains_<name>[0] >= 0) {
              diff = min(double(category), double(category - uDomains_<name>[0]));
          } else {
              diff = max(double(category), double(category - uDomains_<name>[0]));
          }
          idx = int(max(min(trunc(diff / quantizeDiff), double(numRanges_<name>-1)), 
    double(0)));
          val = uRanges_<name>[idx];
        }
    
        #if doAccum_QuantizeScale_<name> == 1
        if (idx < 0) {
            idx = 0;
        }
        accumIdx = idx;
        return vec4(0,0,0,0);
        #else
        return val;
        #endif
    }
    
    )glsl";
}  // namespace QueryRenderer

#endif  // QUANTIZESCALETEMPLATE_VERT_H_
