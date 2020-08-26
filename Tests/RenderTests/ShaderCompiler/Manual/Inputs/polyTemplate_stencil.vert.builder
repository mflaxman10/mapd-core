{
  "baseTemplate": "Marks/polyTemplate_stencil.vert",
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
      "string2": "int64_t",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTfillColorEnum",
      "string2": "INT64_ARB",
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
      "string2": "struct PolyDataType {\n  int64_t followers;\n  int64_t country;\n};\nlayout(std430) buffer PolyData {\n  PolyDataType polyData[];\n};",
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
      "name": "kReplaceFirstTag",
      "string1": "numid",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFuncDef",
      "string1": "getfillColor",
      "string2": "\n// BEGIN SCALE thresholdScaleTemplate.vert\n\n#define domainType_fill_color_by_followers_fillColor int64_t\n#define rangeType_fill_color_by_followers_fillColor vec4\n\n#define numRanges_fill_color_by_followers_fillColor 6\n#define numDomains_fill_color_by_followers_fillColor 5\n\nlayout(std140) uniform THRESHOLD_SCALE_UBO_TYPE_fill_color_by_followers_fillColor {\n  domainType_fill_color_by_followers_fillColor uDomains_fill_color_by_followers_fillColor[numDomains_fill_color_by_followers_fillColor];\n  domainType_fill_color_by_followers_fillColor nullDomainVal_fill_color_by_followers_fillColor;\n  rangeType_fill_color_by_followers_fillColor uRanges_fill_color_by_followers_fillColor[numRanges_fill_color_by_followers_fillColor];\n  rangeType_fill_color_by_followers_fillColor nullRangeVal_fill_color_by_followers_fillColor;\n};\n\n//\n// Null value handling\n//\n// stub\nbool isNullValFunc_fill_color_by_followers_fillColor(in domainType_fill_color_by_followers_fillColor) { return false; }\n\n// pass-through\nbool isNullValPassThru_fill_color_by_followers_fillColor(in domainType_fill_color_by_followers_fillColor val) {\n    return false;\n}\n\n// check\nbool isNullVal_fill_color_by_followers_fillColor(in domainType_fill_color_by_followers_fillColor val) {\n    if (val == nullDomainVal_fill_color_by_followers_fillColor) {\n        return true;\n    }\n    return false;\n}\n\n#define doAccum_ThresholdScale_fill_color_by_followers_fillColor 0\n\n#if doAccum_ThresholdScale_fill_color_by_followers_fillColor == 1\n#if supportsGeoAccum == 1\nout int gAccumIdx;\n#else\nflat out int accumIdx;   // the ordinal domain index for accumulations\n#endif\n#endif\n\nrangeType_fill_color_by_followers_fillColor evalThresholdScale_fill_color_by_followers_fillColor(in domainType_fill_color_by_followers_fillColor category) {\n        int idx = -1;\n        rangeType_fill_color_by_followers_fillColor val = rangeType_fill_color_by_followers_fillColor(0);\n        if (isNullValFunc_fill_color_by_followers_fillColor(category)) {\n            idx = numRanges_fill_color_by_followers_fillColor;\n            val = nullRangeVal_fill_color_by_followers_fillColor;\n        } else {\n            for(int i=0; i<numDomains_fill_color_by_followers_fillColor; i++) {\n                if(category < uDomains_fill_color_by_followers_fillColor[i]) {\n                idx = i;\n                break;\n                }\n            }\n            if (idx < 0) {\n            idx = numRanges_fill_color_by_followers_fillColor - 1;\n            }\n            val = uRanges_fill_color_by_followers_fillColor[idx];\n    }\n    #if doAccum_ThresholdScale_fill_color_by_followers_fillColor == 1\n    #if supportsGeoAccum == 1\n        gAccumIdx = idx;\n    #else\n        accumIdx = idx;\n    #endif\n        return vec4(0,0,0,0);\n    #else\n        return val;\n    #endif\n}\n\n// END SCALE thresholdScaleTemplate.vert\n",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "getfillColor(polyData[iSSBOIndex].<fillColor>)",
      "string2": "evalThresholdScale_fill_color_by_followers_fillColor(domainType_fill_color_by_followers_fillColor(polyData[iSSBOIndex].followers))",
      "required": false
    },
    {
      "name": "kInsertBeforeFunc",
      "string1": "projectx",
      "string2": "\nlayout(std140) uniform PROJECTION_UBO_TYPE_x {\n  dmat3x2 uProjectionViewProjMatrix;\n};\n",
      "required": false
    },
    {
      "name": "kInsertBeforeFunc",
      "string1": "projectx",
      "string2": "\n",
      "required": false
    },
    {
      "name": "kReplaceFuncDef",
      "string1": "projectx",
      "string2": "inTx projectx(in inTx x){\n\n    return inTx( (double(x) + uProjectionViewProjMatrix[2][0]) * uProjectionViewProjMatrix[0][0] * double(viewport.width) );\n}",
      "required": false
    },
    {
      "name": "kReplaceFuncDef",
      "string1": "projecty",
      "string2": "inTy projecty(in inTy y){\n\n    return inTy( (double(y) + uProjectionViewProjMatrix[2][1]) * uProjectionViewProjMatrix[1][1] * double(viewport.height) );\n}",
      "required": false
    }
  ]
}