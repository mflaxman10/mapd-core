// BEGIN SCALE quantizeScaleTemplate.vert

#define domainType_<name> <domainType>
#define rangeType_<name> <rangeType>

#define numRanges_<name> <numRanges>

layout(std140) uniform QUANTIZE_SCALE_UBO_TYPE_<uniqueUboSuffix> {
  domainType_<name> uDomains_<name>[2];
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

#define doAccum_QuantizeScale_<name> <doAccum>

#if doAccum_QuantizeScale_<name> == 1
#if supportsGeoAccum == 1
out int gAccumIdx;
#else
flat out int accumIdx;   // the ordinal domain index for accumulations
#endif
#endif

// TODO(croot): right now, if the quantize scale is a density
// accumulation, we still find the index via the following math
// unnecessarily. The better approach is to make a subroutine
// or an additional #if/#else ... but that will take a little
// bit of work. Right now (as of 07/15/16) I'm changing
// accumulatorScale_1stPass_frag.h to automatically set the
// accumulator texture index to 0 rather than using 'accumTx'
rangeType_<name> evalQuantizeScale_<name>(in domainType_<name> category) {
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
    double quantizeDiff = double(uDomains_<name>[1] - uDomains_<name>[0]) / double(numRanges_<name>);
    idx = clamp(int(trunc(diff / quantizeDiff)), 0, numRanges_<name>-1);
    val = uRanges_<name>[idx];
  }

#if doAccum_QuantizeScale_<name> == 1
  if (idx < 0) {
    idx = 0;
  }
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

// END SCALE quantizeScaleTemplate.vert
