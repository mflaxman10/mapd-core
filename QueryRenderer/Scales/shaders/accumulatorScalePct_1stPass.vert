// BEGIN SCALE accumulatorScalePct_1stPass.vert

#define domainType_<name> <domainType>
#define domainTypeEnum_<name> <domainTypeEnum>
#define rangeType_<name> <rangeType>
#define rangeTypeEnum_<name> <rangeTypeEnum>

layout(<uniformBufferMemoryLayout>) uniform ACCUMULATOR_SCALE_PCT_1ST_PASS_UBO_TYPE_<name> {
  domainType_<name> uPctVal_<name>;
  domainType_<name> uPctMargin_<name>;
};

#if supportsGeoAccum == 1
layout(location = 1) out int gAccumIdx;
#else
layout(location = 1) flat out int accumIdx;
#endif

rangeType_<name> evalPctScale_<name>(in domainType_<name> inval) {
  int idx = -1;
  if (inval >= uPctVal_<name> - uPctMargin_<name> && inval <= uPctVal_<name> + uPctMargin_<name>) {
    idx = 0;
  }
#if supportsGeoAccum == 1
  gAccumIdx = idx;
#else
  accumIdx = idx;
#endif
  return rangeType_<name>(0);
}

// END SCALE accumulatorScalePct_1stPass.vert
