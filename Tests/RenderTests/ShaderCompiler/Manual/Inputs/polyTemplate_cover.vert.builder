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
      "string2": "struct PolyDataType {\n  int population;\n  uint rowid;\n};\nlayout(std430) readonly buffer PolyData {\n  PolyDataType polyData[];\n};",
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
      "name": "kReplaceWithSubBuilder",
      "string1": "getfillColor",
      "string2": "",
      "sub_builder": {
        "baseTemplate": "Scales/quantizeScaleTemplate.vert",
        "operators": [
          {
            "name": "kReplaceFirstTag",
            "string1": "domainType",
            "string2": "int",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "domainTypeEnum",
            "string2": "INT",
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
            "string2": "2",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numRanges",
            "string2": "5",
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
            "string2": "fillColor_fillColor",
            "required": false
          }
        ]
      },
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