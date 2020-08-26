{
  "baseTemplate": "Marks/polyTemplate_cover.vert",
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
      "string1": "inTfillColorType",
      "string2": "int",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTfillColorEnum",
      "string2": "INT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTfillColorType",
      "string2": "vec4",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTfillColorEnum",
      "string2": "FLOAT_VEC4",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTfillOpacityType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTfillOpacityEnum",
      "string2": "FLOAT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTfillOpacityType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTfillOpacityEnum",
      "string2": "FLOAT",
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
      "string2": "FLOAT",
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
      "string2": "FLOAT",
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
      "string2": "DOUBLE",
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
      "string2": "DOUBLE",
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
      "string2": "DOUBLE",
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
      "string2": "DOUBLE",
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
      "string1": "polyData",
      "string2": "struct PolyDataType {\n  int population;\n  uint rowid;\n};\nlayout(std430) buffer PolyData {\n  PolyDataType polyData[];\n};",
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
      "string1": "polyData[iSSBOIndex].<id>",
      "string2": "polyData[iSSBOIndex].rowid",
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
      "string1": "getfillColor",
      "string2": "\n// BEGIN SCALE quantizeScaleTemplate.vert\n\n#define domainType_fillColor_fillColor int\n#define rangeType_fillColor_fillColor vec4\n\n#define numRanges_fillColor_fillColor 5\n\nlayout(std140) uniform QUANTIZE_SCALE_UBO_TYPE_fillColor_fillColor {\n  domainType_fillColor_fillColor uDomains_fillColor_fillColor[2];\n  domainType_fillColor_fillColor nullDomainVal_fillColor_fillColor;\n  rangeType_fillColor_fillColor uRanges_fillColor_fillColor[numRanges_fillColor_fillColor];\n  rangeType_fillColor_fillColor nullRangeVal_fillColor_fillColor;\n};\n\n//\n// Null value handling\n//\n// stub\nbool isNullValFunc_fillColor_fillColor(in domainType_fillColor_fillColor) { return false; }\n\n// passthrough\nbool isNullValPassThru_fillColor_fillColor(in domainType_fillColor_fillColor val) {\n  return false;\n}\n\n// check\nbool isNullVal_fillColor_fillColor(in domainType_fillColor_fillColor val) {\n  if (val == nullDomainVal_fillColor_fillColor) {\n    return true;\n  }\n  return false;\n}\n\n#define doAccum_QuantizeScale_fillColor_fillColor 0\n\n#if doAccum_QuantizeScale_fillColor_fillColor == 1\n#if supportsGeoAccum == 1\nout int gAccumIdx;\n#else\nflat out int accumIdx;   // the ordinal domain index for accumulations\n#endif\n#endif\n\n// TODO(croot): right now, if the quantize scale is a density\n// accumulation, we still find the index via the following math\n// unnecessarily. The better approach is to make a subroutine\n// or an additional #if/#else ... but that will take a little\n// bit of work. Right now (as of 07/15/16) I'm changing\n// accumulatorScale_1stPass_frag.h to automatically set the\n// accumulator texture index to 0 rather than using 'accumTx'\nrangeType_fillColor_fillColor evalQuantizeScale_fillColor_fillColor(in domainType_fillColor_fillColor category) {\n  int idx = -1;\n  rangeType_fillColor_fillColor val = rangeType_fillColor_fillColor(0);\n  if (isNullValFunc_fillColor_fillColor(category)) {\n    idx = numRanges_fillColor_fillColor;\n    val = nullRangeVal_fillColor_fillColor;\n  } else {\n    double diff;\n    double d0 = double(uDomains_fillColor_fillColor[0]);\n    double d1 = double(uDomains_fillColor_fillColor[1]);\n    double dcat = double(category);\n    if (uDomains_fillColor_fillColor[0] >= domainType_fillColor_fillColor(0)) {\n      diff = min(dcat, dcat - d0);\n    } else {\n      diff = max(dcat, dcat - d0);\n    }\n    double quantizeDiff = (d1 - d0) / double(numRanges_fillColor_fillColor);\n    idx = int(clamp(trunc(diff / quantizeDiff), double(0), double(numRanges_fillColor_fillColor-1)));\n    val = uRanges_fillColor_fillColor[idx];\n  }\n\n#if doAccum_QuantizeScale_fillColor_fillColor == 1\n  if (idx < 0) {\n    idx = 0;\n  }\n#if supportsGeoAccum == 1\n  gAccumIdx = idx;\n#else\n  accumIdx = idx;\n#endif\n  return vec4(0,0,0,0);\n#else\n  return val;\n#endif\n}\n\n// END SCALE quantizeScaleTemplate.vert\n",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "getfillColor(polyData[iSSBOIndex].<fillColor>)",
      "string2": "evalQuantizeScale_fillColor_fillColor(polyData[iSSBOIndex].population)",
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
      "call": "transformfillColorToRGB",
      "target": "transformRGBtoRGB",
      "required": true
    },
    {
      "call": "isNullValFunc_fillColor_fillColor",
      "target": "isNullValPassThru_fillColor_fillColor",
      "required": false
    }
  ]
}