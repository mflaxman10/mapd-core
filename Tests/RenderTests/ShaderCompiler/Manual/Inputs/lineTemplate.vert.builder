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
      "string2": "int64_t",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTstrokeColorEnum",
      "string2": "5134",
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
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTxEnum",
      "string2": "5126",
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
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTyEnum",
      "string2": "5126",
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
      "string2": "struct LineDataType {\n  int64_t color;\n  int64_t size;\n  int64_t rowid;\n};\nlayout(std430) buffer LineData {\n  LineDataType lineData[];\n};",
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
      "string2": "\n// BEGIN SCALE ordinalScaleTemplate.vert\n\n#define domainType_lines_strokeColor_strokeColor int64_t\n#define rangeType_lines_strokeColor_strokeColor vec4\n\n#define numDomains_lines_strokeColor_strokeColor 20\n#define numRanges_lines_strokeColor_strokeColor 20\n\nlayout(std140) uniform ORDINAL_SCALE_UBO_TYPE_lines_strokeColor_strokeColor {\n  domainType_lines_strokeColor_strokeColor uDomains_lines_strokeColor_strokeColor[numDomains_lines_strokeColor_strokeColor];\n  domainType_lines_strokeColor_strokeColor nullDomainVal_lines_strokeColor_strokeColor;\n  rangeType_lines_strokeColor_strokeColor uRanges_lines_strokeColor_strokeColor[numRanges_lines_strokeColor_strokeColor];\n  rangeType_lines_strokeColor_strokeColor nullRangeVal_lines_strokeColor_strokeColor;\n  rangeType_lines_strokeColor_strokeColor uDefault_lines_strokeColor_strokeColor;\n};\n\n//\n// Null value handling\n//\n// stub\nbool isNullValFunc_lines_strokeColor_strokeColor(in domainType_lines_strokeColor_strokeColor) { return false; }\n\n// pass-through\n// TODO(scb): Doesn't need to be a 'subroutine'\nbool isNullVal_lines_strokeColor_strokeColor(in domainType_lines_strokeColor_strokeColor val) {\n  if (val == nullDomainVal_lines_strokeColor_strokeColor) {\n    return true;\n  }\n  return false;\n}\n\n#define doAccum_OrdinalScale_lines_strokeColor_strokeColor 0\n\n#if doAccum_OrdinalScale_lines_strokeColor_strokeColor == 1\n#if supportsGeoAccum == 1\nout int gAccumIdx;\n#else\nflat out int accumIdx;   // the ordinal domain index for accumulations\n#endif\n#endif\n\nrangeType_lines_strokeColor_strokeColor evalOrdinalScale_lines_strokeColor_strokeColor(in domainType_lines_strokeColor_strokeColor category) {\n  int idx = -1;\n  rangeType_lines_strokeColor_strokeColor val = uDefault_lines_strokeColor_strokeColor;\n  if (isNullValFunc_lines_strokeColor_strokeColor(category)) {\n    idx = numDomains_lines_strokeColor_strokeColor + 1;\n    val = nullRangeVal_lines_strokeColor_strokeColor;\n  } else {\n    int i = 0;\n    while (i < numDomains_lines_strokeColor_strokeColor) {\n      if (uDomains_lines_strokeColor_strokeColor[i] == category) {\n        idx = i;\n        break;\n      }\n      ++i;\n    }\n\n    if (idx >= 0) {\n      idx = idx % numRanges_lines_strokeColor_strokeColor;\n      val = uRanges_lines_strokeColor_strokeColor[idx];\n    }\n  }\n\n#if doAccum_OrdinalScale_lines_strokeColor_strokeColor == 1\n  if (idx < 0) {\n    idx = numDomains_lines_strokeColor_strokeColor;\n  }\n#if supportsGeoAccum == 1\n  gAccumIdx = idx;\n#else\n  accumIdx = idx;\n#endif\n#endif\n\n  return val;\n}\n\n// END SCALE ordinalScaleTemplate.vert\n",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "getstrokeColor(lineData[iSSBOIndex].<strokeColor>)",
      "string2": "evalOrdinalScale_lines_strokeColor_strokeColor(domainType_lines_strokeColor_strokeColor(lineData[iSSBOIndex].color))",
      "required": false
    },
    {
      "name": "kReplaceFuncDef",
      "string1": "getx",
      "string2": "\n// BEGIN SCALE quantitativeScaleTemplate.vert\n\n#define domainType_x_x double\n#define domainTypeEnum_x_x 5130\n#define rangeType_x_x float\n#define rangeTypeEnum_x_x 5126\n\n#define numDomains_x_x 2\n#define numRanges_x_x 2\n#define useClamp_x_x 0\n\nlayout(std140) uniform QUANTITATIVE_SCALE_UBO_TYPE_x_x {\n  domainType_x_x uDomains_x_x[numDomains_x_x];\n  domainType_x_x nullDomainVal_x_x;\n  rangeType_x_x uRanges_x_x[numRanges_x_x];\n  rangeType_x_x nullRangeVal_x_x;\n  float uExponent_x_x;\n};\n\n//\n// Null value handling\n//\n// stub\nbool isNullValFunc_x_x(in domainType_x_x val) { return false; }\n\n// Pass-through\nbool isNullValPassThru_x_x(in domainType_x_x val) {\n  return false;\n}\n\n// Check\nbool isNullVal_x_x(in domainType_x_x val) {\n  if (val == nullDomainVal_x_x) {\n    return true;\n  }\n  return false;\n}\n\n#define doAccum_QuantitativeScale_x_x 0\n\n#if doAccum_QuantitativeScale_x_x == 1\n#if supportsGeoAccum == 1\nout int gAccumIdx;\n#else\nflat out int accumIdx;   // the ordinal domain index for accumulations\n#endif\n#else\n\n//\n// Quantitative transform prototype\n//\n// Stub\ndomainType_x_x quantTransform_x_x(in domainType_x_x val) { return val; }\n\n// pass-through\ndomainType_x_x passThruTransform_x_x(in domainType_x_x val) {\n  return val;\n}\n\n// log\ndomainType_x_x logTransform_x_x(in domainType_x_x val) {\n  return domainType_x_x(log(float(val)));\n}\n\n// pow\ndomainType_x_x powTransform_x_x(in domainType_x_x val) {\n  return domainType_x_x(pow(float(val), uExponent_x_x));\n}\n\n// sqrt\ndomainType_x_x sqrtTransform_x_x(in domainType_x_x val) {\n#if domainTypeEnum_x_x == DOUBLE\n  return sqrt(val);\n#elif domainTypeEnum_x_x == UNSIGNED_INT64_NV || domainTypeEnum_x_x == INT64_NV\n  return domainType_x_x(sqrt(double(val)));\n#else\n  return domainType_x_x(sqrt(float(val)));\n#endif\n}\n\n//\n// Quantitative interpolation (Range)\n//\n// declaration\nrangeType_x_x quantInterp_x_x(\n  in rangeType_x_x v1,\n  in rangeType_x_x,\n#if domainTypeEnum_x_x == DOUBLE || domainTypeEnum_x_x == UNSIGNED_INT64_NV || domainTypeEnum_x_x == INT64_NV\n  in double)\n#else\n  in float)\n#endif\n{ return v1; }\n\n// default\nrangeType_x_x defaultInterp_x_x(\n  in rangeType_x_x v1,\n  in rangeType_x_x v2,\n#if domainTypeEnum_x_x == DOUBLE || domainTypeEnum_x_x == UNSIGNED_INT64_NV || domainTypeEnum_x_x == INT64_NV\n  in double t) {\n#else\n  in float t) {\n#endif\n\n#if domainTypeEnum_x_x == DOUBLE || domainTypeEnum_x_x == UNSIGNED_INT64_NV || domainTypeEnum_x_x == INT64_NV\n#if rangeTypeEnum_x_x == DOUBLE || rangeTypeEnum_x_x == DOUBLE_VEC2 || rangeTypeEnum_x_x == DOUBLE_VEC3 || rangeTypeEnum_x_x == DOUBLE_VEC4\n  return mix(v1, v2, t);\n#else\n  return mix(v1, v2, float(t));\n#endif\n#else\n  return mix(v1, v2, t);\n#endif // if domainTypeEnum_x_x == DOUBLE\n}\n\n// Hsl / Hcl\nrangeType_x_x colorInterpHslHcl_x_x(\n  in rangeType_x_x v1,\n  in rangeType_x_x v2,\n#if domainTypeEnum_x_x == DOUBLE || domainTypeEnum_x_x == UNSIGNED_INT64_NV || domainTypeEnum_x_x == INT64_NV\n  in double t) {\n#else\n  in float t) {\n#endif\n#if rangeTypeEnum_x_x == FLOAT_VEC4\n  if (abs(v1[0] - v2[0]) > 180.0) {\n    if (v1[0] < v2[0]) {\n      v1[0] += 360.0;\n    } else {\n      v2[0] += 360.0;\n    }\n  }\n#endif\n  return defaultInterp_x_x(v1, v2, t);\n}\n\n// Hsl / Hcl long\nrangeType_x_x colorInterpHslHclLong_x_x(\n  in rangeType_x_x v1,\n  in rangeType_x_x v2,\n#if domainTypeEnum_x_x == DOUBLE || domainTypeEnum_x_x == UNSIGNED_INT64_NV || domainTypeEnum_x_x == INT64_NV\n  in double t) {\n#else\n  in float t) {\n#endif\n#if rangeTypeEnum_x_x == FLOAT_VEC4\n  float absval = abs(v1[0] - v2[0]);\n  if (absval > 0 && absval < 180.0) {\n    if (v1[0] < v2[0]) {\n      v2[0] += 360.0;\n    } else {\n      v1[0] += 360.0;\n    }\n  }\n#endif\n  return defaultInterp_x_x(v1, v2, t);\n}\n\n#endif // doAccum_QuantitativeScale_x_x\n\nrangeType_x_x evalQuantitativeScale_x_x(in domainType_x_x domainVal) {\n  domainType_x_x val1;\n  domainType_x_x val2;\n  int idx1, idx2;\n\n#if doAccum_QuantitativeScale_x_x == 1\n#if supportsGeoAccum == 1\n  gAccumIdx = 0;\n#else\n  accumIdx = 0;\n#endif\n  return uRanges_x_x[0];\n#else\n  if (isNullValFunc_x_x(domainVal)) {\n    return nullRangeVal_x_x;\n  }\n\n  domainType_x_x transformedVal = quantTransform_x_x(domainVal);\n#if numDomains_x_x == 1 || numRanges_x_x == 1\n  idx1 = 0;\n  idx2 = 0;\n  val1 = uDomains_x_x[0];\n  val2 = uDomains_x_x[0];\n#elif numDomains_x_x == 2 || numRanges_x_x == 2\n  idx1 = 0;\n  idx2 = 1;\n  val1 = uDomains_x_x[0];\n  val2 = uDomains_x_x[1];\n#else\n  int startIdx = 0;\n  int endIdx = numDomains_x_x - 1;\n  domainType_x_x midVal;\n\n  if (transformedVal <= uDomains_x_x[startIdx]) {\n    idx1 = startIdx;\n    idx2 = startIdx+1;\n  } else if (transformedVal >= uDomains_x_x[endIdx]) {\n    idx1 = endIdx-1;\n    idx2 = endIdx;\n  } else {\n    while (true) {\n      int midIdx = startIdx + (endIdx - startIdx) / 2;\n      if (midIdx == startIdx) {\n        if (transformedVal == uDomains_x_x[midIdx-1]) {\n          idx1 = midIdx - 1;\n          idx2 = midIdx;\n        } else {\n          idx1 = midIdx;\n          idx2 = endIdx;\n        }\n        break;\n      } else {\n        midVal = uDomains_x_x[midIdx];\n        if (transformedVal == midVal) {\n          if (midVal == uDomains_x_x[midIdx-1]) {\n            idx1 = midIdx - 1;\n            idx2 = midIdx;\n          } else {\n            idx1 = midIdx;\n            idx2 = midIdx+1;\n          }\n          break;\n        } else if (transformedVal > midVal) {\n          startIdx = midIdx;\n        } else {\n          endIdx = midIdx;\n        }\n      }\n    }\n  }\n\n  val1 = uDomains_x_x[idx1];\n  val2 = uDomains_x_x[idx2];\n#endif\n\n\n#if domainTypeEnum_x_x == DOUBLE\n  double t = (transformedVal - val1) / (val2 - val1);\n#elif domainTypeEnum_x_x == INT64_NV\n  double t = double(transformedVal - val1) / double(val2 - val1);\n#elif domainTypeEnum_x_x == UNSIGNED_INT64_NV\n  double num;\n  if (transformedVal < val1) {\n    num = -1 * double(val1 - transformedVal);\n  } else {\n    num = double(transformedVal - val1);\n  }\n  double t = num / double(val2 - val1);\n#else\n  float t = (float(transformedVal) - float(val1)) / (float(val2) - float(val1));\n#endif\n  if (val2 == val1 || isnan(t)) {\n    t = 0.5;\n  }\n\n#if useClamp_x_x == 1\n  t = clamp(t, 0.0, 1.0);\n#endif\n\n  return quantInterp_x_x(uRanges_x_x[idx1], uRanges_x_x[idx2], t);\n#endif // doAccum_QuantitativeScale_x_x\n}\n\n// END SCALE quantitativeScaleTemplate.vert\n",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "getx(projectx(x))",
      "string2": "evalQuantitativeScale_x_x(x)",
      "required": false
    },
    {
      "name": "kReplaceFuncDef",
      "string1": "gety",
      "string2": "\n// BEGIN SCALE quantitativeScaleTemplate.vert\n\n#define domainType_y_y double\n#define domainTypeEnum_y_y 5130\n#define rangeType_y_y float\n#define rangeTypeEnum_y_y 5126\n\n#define numDomains_y_y 2\n#define numRanges_y_y 2\n#define useClamp_y_y 0\n\nlayout(std140) uniform QUANTITATIVE_SCALE_UBO_TYPE_y_y {\n  domainType_y_y uDomains_y_y[numDomains_y_y];\n  domainType_y_y nullDomainVal_y_y;\n  rangeType_y_y uRanges_y_y[numRanges_y_y];\n  rangeType_y_y nullRangeVal_y_y;\n  float uExponent_y_y;\n};\n\n//\n// Null value handling\n//\n// stub\nbool isNullValFunc_y_y(in domainType_y_y val) { return false; }\n\n// Pass-through\nbool isNullValPassThru_y_y(in domainType_y_y val) {\n  return false;\n}\n\n// Check\nbool isNullVal_y_y(in domainType_y_y val) {\n  if (val == nullDomainVal_y_y) {\n    return true;\n  }\n  return false;\n}\n\n#define doAccum_QuantitativeScale_y_y 0\n\n#if doAccum_QuantitativeScale_y_y == 1\n#if supportsGeoAccum == 1\nout int gAccumIdx;\n#else\nflat out int accumIdx;   // the ordinal domain index for accumulations\n#endif\n#else\n\n//\n// Quantitative transform prototype\n//\n// Stub\ndomainType_y_y quantTransform_y_y(in domainType_y_y val) { return val; }\n\n// pass-through\ndomainType_y_y passThruTransform_y_y(in domainType_y_y val) {\n  return val;\n}\n\n// log\ndomainType_y_y logTransform_y_y(in domainType_y_y val) {\n  return domainType_y_y(log(float(val)));\n}\n\n// pow\ndomainType_y_y powTransform_y_y(in domainType_y_y val) {\n  return domainType_y_y(pow(float(val), uExponent_y_y));\n}\n\n// sqrt\ndomainType_y_y sqrtTransform_y_y(in domainType_y_y val) {\n#if domainTypeEnum_y_y == DOUBLE\n  return sqrt(val);\n#elif domainTypeEnum_y_y == UNSIGNED_INT64_NV || domainTypeEnum_y_y == INT64_NV\n  return domainType_y_y(sqrt(double(val)));\n#else\n  return domainType_y_y(sqrt(float(val)));\n#endif\n}\n\n//\n// Quantitative interpolation (Range)\n//\n// declaration\nrangeType_y_y quantInterp_y_y(\n  in rangeType_y_y v1,\n  in rangeType_y_y,\n#if domainTypeEnum_y_y == DOUBLE || domainTypeEnum_y_y == UNSIGNED_INT64_NV || domainTypeEnum_y_y == INT64_NV\n  in double)\n#else\n  in float)\n#endif\n{ return v1; }\n\n// default\nrangeType_y_y defaultInterp_y_y(\n  in rangeType_y_y v1,\n  in rangeType_y_y v2,\n#if domainTypeEnum_y_y == DOUBLE || domainTypeEnum_y_y == UNSIGNED_INT64_NV || domainTypeEnum_y_y == INT64_NV\n  in double t) {\n#else\n  in float t) {\n#endif\n\n#if domainTypeEnum_y_y == DOUBLE || domainTypeEnum_y_y == UNSIGNED_INT64_NV || domainTypeEnum_y_y == INT64_NV\n#if rangeTypeEnum_y_y == DOUBLE || rangeTypeEnum_y_y == DOUBLE_VEC2 || rangeTypeEnum_y_y == DOUBLE_VEC3 || rangeTypeEnum_y_y == DOUBLE_VEC4\n  return mix(v1, v2, t);\n#else\n  return mix(v1, v2, float(t));\n#endif\n#else\n  return mix(v1, v2, t);\n#endif // if domainTypeEnum_y_y == DOUBLE\n}\n\n// Hsl / Hcl\nrangeType_y_y colorInterpHslHcl_y_y(\n  in rangeType_y_y v1,\n  in rangeType_y_y v2,\n#if domainTypeEnum_y_y == DOUBLE || domainTypeEnum_y_y == UNSIGNED_INT64_NV || domainTypeEnum_y_y == INT64_NV\n  in double t) {\n#else\n  in float t) {\n#endif\n#if rangeTypeEnum_y_y == FLOAT_VEC4\n  if (abs(v1[0] - v2[0]) > 180.0) {\n    if (v1[0] < v2[0]) {\n      v1[0] += 360.0;\n    } else {\n      v2[0] += 360.0;\n    }\n  }\n#endif\n  return defaultInterp_y_y(v1, v2, t);\n}\n\n// Hsl / Hcl long\nrangeType_y_y colorInterpHslHclLong_y_y(\n  in rangeType_y_y v1,\n  in rangeType_y_y v2,\n#if domainTypeEnum_y_y == DOUBLE || domainTypeEnum_y_y == UNSIGNED_INT64_NV || domainTypeEnum_y_y == INT64_NV\n  in double t) {\n#else\n  in float t) {\n#endif\n#if rangeTypeEnum_y_y == FLOAT_VEC4\n  float absval = abs(v1[0] - v2[0]);\n  if (absval > 0 && absval < 180.0) {\n    if (v1[0] < v2[0]) {\n      v2[0] += 360.0;\n    } else {\n      v1[0] += 360.0;\n    }\n  }\n#endif\n  return defaultInterp_y_y(v1, v2, t);\n}\n\n#endif // doAccum_QuantitativeScale_y_y\n\nrangeType_y_y evalQuantitativeScale_y_y(in domainType_y_y domainVal) {\n  domainType_y_y val1;\n  domainType_y_y val2;\n  int idx1, idx2;\n\n#if doAccum_QuantitativeScale_y_y == 1\n#if supportsGeoAccum == 1\n  gAccumIdx = 0;\n#else\n  accumIdx = 0;\n#endif\n  return uRanges_y_y[0];\n#else\n  if (isNullValFunc_y_y(domainVal)) {\n    return nullRangeVal_y_y;\n  }\n\n  domainType_y_y transformedVal = quantTransform_y_y(domainVal);\n#if numDomains_y_y == 1 || numRanges_y_y == 1\n  idx1 = 0;\n  idx2 = 0;\n  val1 = uDomains_y_y[0];\n  val2 = uDomains_y_y[0];\n#elif numDomains_y_y == 2 || numRanges_y_y == 2\n  idx1 = 0;\n  idx2 = 1;\n  val1 = uDomains_y_y[0];\n  val2 = uDomains_y_y[1];\n#else\n  int startIdx = 0;\n  int endIdx = numDomains_y_y - 1;\n  domainType_y_y midVal;\n\n  if (transformedVal <= uDomains_y_y[startIdx]) {\n    idx1 = startIdx;\n    idx2 = startIdx+1;\n  } else if (transformedVal >= uDomains_y_y[endIdx]) {\n    idx1 = endIdx-1;\n    idx2 = endIdx;\n  } else {\n    while (true) {\n      int midIdx = startIdx + (endIdx - startIdx) / 2;\n      if (midIdx == startIdx) {\n        if (transformedVal == uDomains_y_y[midIdx-1]) {\n          idx1 = midIdx - 1;\n          idx2 = midIdx;\n        } else {\n          idx1 = midIdx;\n          idx2 = endIdx;\n        }\n        break;\n      } else {\n        midVal = uDomains_y_y[midIdx];\n        if (transformedVal == midVal) {\n          if (midVal == uDomains_y_y[midIdx-1]) {\n            idx1 = midIdx - 1;\n            idx2 = midIdx;\n          } else {\n            idx1 = midIdx;\n            idx2 = midIdx+1;\n          }\n          break;\n        } else if (transformedVal > midVal) {\n          startIdx = midIdx;\n        } else {\n          endIdx = midIdx;\n        }\n      }\n    }\n  }\n\n  val1 = uDomains_y_y[idx1];\n  val2 = uDomains_y_y[idx2];\n#endif\n\n\n#if domainTypeEnum_y_y == DOUBLE\n  double t = (transformedVal - val1) / (val2 - val1);\n#elif domainTypeEnum_y_y == INT64_NV\n  double t = double(transformedVal - val1) / double(val2 - val1);\n#elif domainTypeEnum_y_y == UNSIGNED_INT64_NV\n  double num;\n  if (transformedVal < val1) {\n    num = -1 * double(val1 - transformedVal);\n  } else {\n    num = double(transformedVal - val1);\n  }\n  double t = num / double(val2 - val1);\n#else\n  float t = (float(transformedVal) - float(val1)) / (float(val2) - float(val1));\n#endif\n  if (val2 == val1 || isnan(t)) {\n    t = 0.5;\n  }\n\n#if useClamp_y_y == 1\n  t = clamp(t, 0.0, 1.0);\n#endif\n\n  return quantInterp_y_y(uRanges_y_y[idx1], uRanges_y_y[idx2], t);\n#endif // doAccum_QuantitativeScale_y_y\n}\n\n// END SCALE quantitativeScaleTemplate.vert\n",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "gety(projecty(y))",
      "string2": "evalQuantitativeScale_y_y(y)",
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
      "call": "quantInterp_x_x",
      "target": "defaultInterp_x_x",
      "required": true
    },
    {
      "call": "quantTransform_x_x",
      "target": "passThruTransform_x_x",
      "required": true
    },
    {
      "call": "isNullValFunc_lines_strokeColor_strokeColor",
      "target": "isNullVal_lines_strokeColor_strokeColor",
      "required": false
    },
    {
      "call": "isNullValFunc_x_x",
      "target": "isNullValPassThru_x_x",
      "required": false
    },
    {
      "call": "quantInterp_y_y",
      "target": "defaultInterp_y_y",
      "required": true
    },
    {
      "call": "quantTransform_y_y",
      "target": "passThruTransform_y_y",
      "required": true
    },
    {
      "call": "isNullValFunc_y_y",
      "target": "isNullValPassThru_y_y",
      "required": false
    }
  ]
}
