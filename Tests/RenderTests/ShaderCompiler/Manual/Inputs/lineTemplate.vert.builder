{
  "baseTemplate": "Marks/lineTemplate.vert",
  "operators": [
    {
      "name": "kReplaceFirstTag",
      "string1": "usePerVertColor",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "usePerVertOpacity",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "usePerVertFillOpacity",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "usePerVertWidth",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "usePerVertStrokeOpacity",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "usePerVertId",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTlineJoinType",
      "string2": "int",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTlineJoinEnum",
      "string2": "5124",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTlineJoinType",
      "string2": "int",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTlineJoinEnum",
      "string2": "5124",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTmiterLimitType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTmiterLimitEnum",
      "string2": "5126",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTmiterLimitType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTmiterLimitEnum",
      "string2": "5126",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTopacityType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTopacityEnum",
      "string2": "5126",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTopacityType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTopacityEnum",
      "string2": "5126",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTstrokeColorType",
      "string2": "int",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTstrokeColorEnum",
      "string2": "5124",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTstrokeColorType",
      "string2": "vec4",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTstrokeColorEnum",
      "string2": "35666",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTstrokeOpacityType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTstrokeOpacityEnum",
      "string2": "5126",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTstrokeOpacityType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTstrokeOpacityEnum",
      "string2": "5126",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTstrokeWidthType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTstrokeWidthEnum",
      "string2": "5126",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTstrokeWidthType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTstrokeWidthEnum",
      "string2": "5126",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTxType",
      "string2": "double",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTxEnum",
      "string2": "5130",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTxType",
      "string2": "double",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTxEnum",
      "string2": "5130",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTyType",
      "string2": "double",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTyEnum",
      "string2": "5130",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTyType",
      "string2": "double",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTyEnum",
      "string2": "5130",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useSSBO",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "lineData",
      "string2": "struct LineDataType {\n  int population;\n  uint rowid;\n};\nlayout(std430) buffer LineData {\n  LineDataType lineData[];\n};",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUx",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUy",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUfillColor",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUid",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUstrokeColor",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUfillOpacity",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUlineJoin",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUmiterLimit",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUopacity",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUstrokeOpacity",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUstrokeWidth",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "lineData[iSSBOIndex].<id>",
      "string2": "lineData[iSSBOIndex].rowid",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "numid",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFuncDef",
      "string1": "getstrokeColor",
      "string2": "\n// BEGIN SCALE quantizeScaleTemplate.vert\n\n#define domainType_strokeColor_strokeColor int\n#define rangeType_strokeColor_strokeColor vec4\n\n#define numRanges_strokeColor_strokeColor 6\n\nlayout(std140) uniform QUANTIZE_SCALE_UBO_TYPE_strokeColor_strokeColor {\n  domainType_strokeColor_strokeColor uDomains_strokeColor_strokeColor[2];\n  domainType_strokeColor_strokeColor nullDomainVal_strokeColor_strokeColor;\n  rangeType_strokeColor_strokeColor uRanges_strokeColor_strokeColor[numRanges_strokeColor_strokeColor];\n  rangeType_strokeColor_strokeColor nullRangeVal_strokeColor_strokeColor;\n};\n\n//\n// Null value handling\n//\n// stub\nbool isNullValFunc_strokeColor_strokeColor(in domainType_strokeColor_strokeColor) { return false; }\n\n// passthrough\nbool isNullValPassThru_strokeColor_strokeColor(in domainType_strokeColor_strokeColor val) {\n  return false;\n}\n\n// check\nbool isNullVal_strokeColor_strokeColor(in domainType_strokeColor_strokeColor val) {\n  if (val == nullDomainVal_strokeColor_strokeColor) {\n    return true;\n  }\n  return false;\n}\n\n#define doAccum_QuantizeScale_strokeColor_strokeColor 0\n\n#if doAccum_QuantizeScale_strokeColor_strokeColor == 1\n#if supportsGeoAccum == 1\nout int gAccumIdx;\n#else\nflat out int accumIdx;   // the ordinal domain index for accumulations\n#endif\n#endif\n\n// TODO(croot): right now, if the quantize scale is a density\n// accumulation, we still find the index via the following math\n// unnecessarily. The better approach is to make a subroutine\n// or an additional #if/#else ... but that will take a little\n// bit of work. Right now (as of 07/15/16) I'm changing\n// accumulatorScale_1stPass_frag.h to automatically set the\n// accumulator texture index to 0 rather than using 'accumTx'\nrangeType_strokeColor_strokeColor evalQuantizeScale_strokeColor_strokeColor(in domainType_strokeColor_strokeColor category) {\n  int idx = -1;\n  rangeType_strokeColor_strokeColor val = rangeType_strokeColor_strokeColor(0);\n  if (isNullValFunc_strokeColor_strokeColor(category)) {\n    idx = numRanges_strokeColor_strokeColor;\n    val = nullRangeVal_strokeColor_strokeColor;\n  } else {\n    double diff;\n    if (uDomains_strokeColor_strokeColor[0] >= 0) {\n      diff = min(double(category), double(category - uDomains_strokeColor_strokeColor[0]));\n    } else {\n      diff = max(double(category), double(category - uDomains_strokeColor_strokeColor[0]));\n    }\n    double quantizeDiff = double(uDomains_strokeColor_strokeColor[1] - uDomains_strokeColor_strokeColor[0]) / double(numRanges_strokeColor_strokeColor);\n    idx = clamp(int(trunc(diff / quantizeDiff)), 0, numRanges_strokeColor_strokeColor-1);\n    val = uRanges_strokeColor_strokeColor[idx];\n  }\n\n#if doAccum_QuantizeScale_strokeColor_strokeColor == 1\n  if (idx < 0) {\n    idx = 0;\n  }\n#if supportsGeoAccum == 1\n  gAccumIdx = idx;\n#else\n  accumIdx = idx;\n#endif\n  return vec4(0,0,0,0);\n#else\n  return val;\n#endif\n}\n\n// END SCALE quantizeScaleTemplate.vert\n",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "getstrokeColor(lineData[iSSBOIndex].<strokeColor>)",
      "string2": "evalQuantizeScale_strokeColor_strokeColor(lineData[iSSBOIndex].population)",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "projectx(x)",
      "string2": "x",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "projecty(y)",
      "string2": "y",
      "required": false
    }
  ],
  "subroutines": [
    {
      "call": "transformstrokeColorToRGB",
      "target": "transformRGBtoRGB",
      "required": true
    },
    {
      "call": "isNullValFunc_strokeColor_strokeColor",
      "target": "isNullValPassThru_strokeColor_strokeColor",
      "required": false
    }
  ]
}