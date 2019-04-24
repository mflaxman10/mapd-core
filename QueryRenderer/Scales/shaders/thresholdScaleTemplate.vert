// BEGIN SCALE thresholdScaleTemplate.vert

#define domainType_<name> <domainType>
#define rangeType_<name> <rangeType>

#define numRanges_<name> <numRanges>
#define numDomains_<name> <numDomains>

layout(std140) uniform THRESHOLD_SCALE_UBO_TYPE_<uniqueUboSuffix> {
  domainType_<name> uDomains_<name>[numDomains_<name>];
  domainType_<name> nullDomainVal_<name>;
  rangeType_<name> uRanges_<name>[numRanges_<name>];
  rangeType_<name> nullRangeVal_<name>;
};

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
#if supportsGeoAccum == 1
out int gAccumIdx;
#else
flat out int accumIdx;   // the ordinal domain index for accumulations
#endif
#endif

rangeType_<name> evalThresholdScale_<name>(in domainType_<name> category) {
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
    #if supportsGeoAccum == 1
        gAccumIdx = idx;
    #else
        accumIdx = idx;
    #endif
        return vec4(0,0,0,0);
    #else
        return val;
    #endif
}

// END SCALE thresholdScaleTemplate.vert
