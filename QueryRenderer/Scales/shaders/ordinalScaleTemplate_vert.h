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
    int i = 0;
    while (i < numDomains_<name>) {
      if (uDomains_<name>[i] == category) {
        idx = i;
        break;
      }
      ++i;
    }

    if (idx >= 0) {
      idx = idx % numRanges_<name>;
      val = uRanges_<name>[idx];
    }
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
