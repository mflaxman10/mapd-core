#include "accumulatorScalePct_1stPass_vert.h"

namespace QueryRenderer {

const std::string AccumulatorScalePct_1stPass_vert::source = R"glsl(
#define domainType_<name> <domainType>
#define domainTypeEnum_<name> <domainTypeEnum>
#define rangeType_<name> <rangeType>
#define rangeTypeEnum_<name> <rangeTypeEnum>
uniform domainType_<name> uPctVal_<name>;
uniform domainType_<name> uPctMargin_<name>;

flat out int accumIdx;

rangeType_<name> getPctScale_<name>(in domainType_<name> inval) {
  int idx = -1;
  if (inval >= uPctVal_<name> - uPctMargin_<name> && inval <= uPctVal_<name> + uPctMargin_<name>) {
    idx = 0;
  }
  accumIdx = idx;
  return rangeType_<name>(0);
}
)glsl";

}  // namespace QueryRenderer
