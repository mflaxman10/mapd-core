{
  "baseTemplate": "Marks/lineTemplate.vert",
  "operators": [
    {
      "name": "kReplaceFirstTag",
      "string1": "VertexProperties",
      "string2": "layout (location = 0) in double x;\nlayout (location = 1) in double y;\n",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "UniformProperties",
      "string2": "LINE_VERT_UBO_TYPE {\n  int lineJoin;\n  float miterLimit;\n  float opacity;\n  float strokeOpacity;\n  float strokeWidth;\n  int uSSBOIndexBase;\n  mat3x2 uViewProjMatrix;\n}",
      "required": false
    },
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
      "string1": "RenderPropertyTypeInfos",
      "string2": "#define inTx double\n#define inTxEnum DOUBLE\n#define outTx float\n#define outTxEnum FLOAT\n\n#define inTopacity float\n#define inTopacityEnum FLOAT\n#define outTopacity float\n#define outTopacityEnum FLOAT\n\n#define inTmiterLimit float\n#define inTmiterLimitEnum FLOAT\n#define outTmiterLimit float\n#define outTmiterLimitEnum FLOAT\n\n#define inTy double\n#define inTyEnum DOUBLE\n#define outTy float\n#define outTyEnum FLOAT\n\n#define inTstrokeWidth float\n#define inTstrokeWidthEnum FLOAT\n#define outTstrokeWidth float\n#define outTstrokeWidthEnum FLOAT\n\n#define inTstrokeOpacity float\n#define inTstrokeOpacityEnum FLOAT\n#define outTstrokeOpacity float\n#define outTstrokeOpacityEnum FLOAT\n\n#define inTstrokeColor int64_t\n#define inTstrokeColorEnum INT64_ARB\n#define outTstrokeColor vec4\n#define outTstrokeColorEnum FLOAT_VEC4\n\n#define inTlineJoin int\n#define inTlineJoinEnum INT\n#define outTlineJoin int\n#define outTlineJoinEnum INT\n\n#define useUlineJoin 1\n#define useUstrokeOpacity 1\n#define useUstrokeWidth 1\n#define useUmiterLimit 1\n#define useUopacity 1\n",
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
      "string2": "struct LineDataType {\n  int64_t color;\n  int64_t size;\n  int64_t rowid;\n};\nlayout(std430) readonly buffer LineData {\n  LineDataType lineData[];\n};",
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
      "string1": "useUx",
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
      "name": "kReplaceWithSubBuilder",
      "string1": "getx",
      "string2": "",
      "sub_builder": {
        "baseTemplate": "Scales/quantitativeScaleTemplate.vert",
        "operators": [
          {
            "name": "kReplaceFirstTag",
            "string1": "domainType",
            "string2": "double",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "domainTypeEnum",
            "string2": "DOUBLE",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "rangeType",
            "string2": "float",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "rangeTypeEnum",
            "string2": "FLOAT",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numDomains",
            "string2": "2",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numRanges",
            "string2": "2",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "doAccum",
            "string2": "0",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "name",
            "string2": "x_x",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "useClamp",
            "string2": "0",
            "required": false
          }
        ]
      },
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "getx(projectx(x))",
      "string2": "evalQuantitativeScale_x_x(x)",
      "required": false
    },
    {
      "name": "kReplaceWithSubBuilder",
      "string1": "gety",
      "string2": "",
      "sub_builder": {
        "baseTemplate": "Scales/quantitativeScaleTemplate.vert",
        "operators": [
          {
            "name": "kReplaceFirstTag",
            "string1": "domainType",
            "string2": "double",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "domainTypeEnum",
            "string2": "DOUBLE",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "rangeType",
            "string2": "float",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "rangeTypeEnum",
            "string2": "FLOAT",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numDomains",
            "string2": "2",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numRanges",
            "string2": "2",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "doAccum",
            "string2": "0",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "name",
            "string2": "y_y",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "useClamp",
            "string2": "0",
            "required": false
          }
        ]
      },
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "gety(projecty(y))",
      "string2": "evalQuantitativeScale_y_y(y)",
      "required": false
    },
    {
      "name": "kReplaceWithSubBuilder",
      "string1": "getstrokeColor",
      "string2": "",
      "sub_builder": {
        "baseTemplate": "Scales/ordinalScaleTemplate.vert",
        "operators": [
          {
            "name": "kReplaceFirstTag",
            "string1": "domainType",
            "string2": "int64_t",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "domainTypeEnum",
            "string2": "INT64_ARB",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "rangeType",
            "string2": "vec4",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "rangeTypeEnum",
            "string2": "FLOAT_VEC4",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numDomains",
            "string2": "20",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numRanges",
            "string2": "20",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "doAccum",
            "string2": "0",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "name",
            "string2": "lines_strokeColor_strokeColor",
            "required": false
          }
        ]
      },
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "getstrokeColor(lineData[iSSBOIndex].<strokeColor>)",
      "string2": "evalOrdinalScale_lines_strokeColor_strokeColor(domainType_lines_strokeColor_strokeColor(lineData[iSSBOIndex].color))",
      "required": false
    }
  ],
  "subroutines": [
    {
      "call": "isNullValFunc_lines_strokeColor_strokeColor",
      "target": "isNullVal_lines_strokeColor_strokeColor",
      "required": false
    },
    {
      "call": "transformstrokeColorToRGB",
      "target": "transformRGBtoRGB",
      "required": true
    },
    {
      "call": "isNullValFunc_x_x",
      "target": "isNullValPassThru_x_x",
      "required": false
    },
    {
      "call": "quantTransform_x_x",
      "target": "passThruTransform_x_x",
      "required": true
    },
    {
      "call": "isNullValFunc_y_y",
      "target": "isNullValPassThru_y_y",
      "required": false
    },
    {
      "call": "quantInterp_x_x",
      "target": "defaultInterp_x_x",
      "required": true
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
    }
  ]
}