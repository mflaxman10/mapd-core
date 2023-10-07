{
  "baseTemplate": "Marks/fastSymbolTemplate.vert",
  "operators": [
    {
      "name": "kReplaceFirstTag",
      "string1": "VertexProperties",
      "string2": "layout (location = 0) in int64_t key;\nlayout (location = 1) in double x;\nlayout (location = 2) in double y;\nlayout (location = 3) in int64_t width;\nlayout (location = 4) in int64_t shape;\nlayout (location = 5) in int64_t height;\nlayout (location = 6) in int64_t fillColor;\nlayout (location = 7) in int64_t id;\n",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "UniformProperties",
      "string2": "FAST_SYMBOL_VERT_UBO_TYPE {\n  float fillOpacity;\n  uint64_t invalidKey;\n  float opacity;\n  vec4 strokeColor;\n  float strokeOpacity;\n  float strokeWidth;\n  float uPivotx;\n  float uPivoty;\n  mat3x2 uVPmatrix;\n  float x2;\n  float xc;\n  float y2;\n  float yc;\n}",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "computeX",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "computeY",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "computeWidth",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "computeHeight",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useKey",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "doHeatmapEdgePad",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "RenderPropertyTypeInfos",
      "string2": "#define inTfillOpacity float\n#define inTfillOpacityEnum FLOAT\n#define outTfillOpacity float\n#define outTfillOpacityEnum FLOAT\n\n#define inTopacity float\n#define inTopacityEnum FLOAT\n#define outTopacity float\n#define outTopacityEnum FLOAT\n\n#define inTstrokeOpacity float\n#define inTstrokeOpacityEnum FLOAT\n#define outTstrokeOpacity float\n#define outTstrokeOpacityEnum FLOAT\n\n#define inTheight int64_t\n#define inTheightEnum INT64_ARB\n#define outTheight int\n#define outTheightEnum INT\n\n#define inTshape int64_t\n#define inTshapeEnum INT64_ARB\n#define outTshape uint\n#define outTshapeEnum UNSIGNED_INT\n\n#define inTxc float\n#define inTxcEnum FLOAT\n#define outTxc float\n#define outTxcEnum FLOAT\n\n#define inTx double\n#define inTxEnum DOUBLE\n#define outTx float\n#define outTxEnum FLOAT\n\n#define inTx2 float\n#define inTx2Enum FLOAT\n#define outTx2 float\n#define outTx2Enum FLOAT\n\n#define inTfillColor int64_t\n#define inTfillColorEnum INT64_ARB\n#define outTfillColor vec4\n#define outTfillColorEnum FLOAT_VEC4\n\n#define inTy2 float\n#define inTy2Enum FLOAT\n#define outTy2 float\n#define outTy2Enum FLOAT\n\n#define inTstrokeWidth float\n#define inTstrokeWidthEnum FLOAT\n#define outTstrokeWidth float\n#define outTstrokeWidthEnum FLOAT\n\n#define inTy double\n#define inTyEnum DOUBLE\n#define outTy float\n#define outTyEnum FLOAT\n\n#define inTstrokeColor vec4\n#define inTstrokeColorEnum FLOAT_VEC4\n#define outTstrokeColor vec4\n#define outTstrokeColorEnum FLOAT_VEC4\n\n#define inTyc float\n#define inTycEnum FLOAT\n#define outTyc float\n#define outTycEnum FLOAT\n\n#define inTwidth int64_t\n#define inTwidthEnum INT64_ARB\n#define outTwidth int\n#define outTwidthEnum INT\n\n#define useUyc 1\n#define useUstrokeColor 1\n#define useUstrokeWidth 1\n#define useUy2 1\n#define useUx2 1\n#define useUxc 1\n#define useUstrokeOpacity 1\n#define useUopacity 1\n#define useUfillOpacity 1\n",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useSSBO",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUkey",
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
      "string1": "useUwidth",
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
      "string1": "useUx",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUshape",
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
      "string1": "useUheight",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUyc",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUstrokeColor",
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
      "string1": "useUy2",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUx2",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUxc",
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
      "string1": "useUopacity",
      "string2": "1",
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
      "string1": "numid",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceWithSubBuilder",
      "string1": "getheight",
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
            "string2": "3",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numRanges",
            "string2": "3",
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
            "string2": "symbol_size_height",
            "required": false
          }
        ]
      },
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "getheight(height)",
      "string2": "evalOrdinalScale_symbol_size_height(domainType_symbol_size_height(height))",
      "required": false
    },
    {
      "name": "kReplaceWithSubBuilder",
      "string1": "getshape",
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
            "string2": "int",
            "required": false
          },
          {
            "name": "kReplaceAllTags",
            "string1": "rangeTypeEnum",
            "string2": "INT",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numDomains",
            "string2": "3",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numRanges",
            "string2": "3",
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
            "string2": "symbol_shape",
            "required": false
          }
        ]
      },
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "getshape(shape)",
      "string2": "evalOrdinalScale_symbol_shape(domainType_symbol_shape(shape))",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "projectxc(xc)",
      "string2": "xc",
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
      "name": "kReplaceAll",
      "string1": "projectx2(x2)",
      "string2": "x2",
      "required": false
    },
    {
      "name": "kReplaceWithSubBuilder",
      "string1": "getfillColor",
      "string2": "",
      "sub_builder": {
        "baseTemplate": "Scales/quantitativeScaleTemplate.vert",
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
            "string2": "color_fillColor",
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
      "string1": "getfillColor(fillColor)",
      "string2": "evalQuantitativeScale_color_fillColor(domainType_color_fillColor(fillColor))",
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "projecty2(y2)",
      "string2": "y2",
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
      "name": "kReplaceAll",
      "string1": "projectyc(yc)",
      "string2": "yc",
      "required": false
    },
    {
      "name": "kReplaceWithSubBuilder",
      "string1": "getwidth",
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
            "string2": "3",
            "required": false
          },
          {
            "name": "kReplaceFirstTag",
            "string1": "numRanges",
            "string2": "3",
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
            "string2": "symbol_size_width",
            "required": false
          }
        ]
      },
      "required": false
    },
    {
      "name": "kReplaceAll",
      "string1": "getwidth(width)",
      "string2": "evalOrdinalScale_symbol_size_width(domainType_symbol_size_width(width))",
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
      "call": "isNullValFunc_symbol_size_width",
      "target": "isNullValPassThru_symbol_size_width",
      "required": false
    },
    {
      "call": "quantTransform_y_y",
      "target": "passThruTransform_y_y",
      "required": true
    },
    {
      "call": "quantInterp_y_y",
      "target": "defaultInterp_y_y",
      "required": true
    },
    {
      "call": "transformfillColorToRGB",
      "target": "transformRGBtoRGB",
      "required": true
    },
    {
      "call": "isNullValFunc_y_y",
      "target": "isNullValPassThru_y_y",
      "required": false
    },
    {
      "call": "isNullValFunc_color_fillColor",
      "target": "isNullValPassThru_color_fillColor",
      "required": false
    },
    {
      "call": "quantTransform_x_x",
      "target": "passThruTransform_x_x",
      "required": true
    },
    {
      "call": "quantTransform_color_fillColor",
      "target": "passThruTransform_color_fillColor",
      "required": true
    },
    {
      "call": "isNullValFunc_symbol_size_height",
      "target": "isNullValPassThru_symbol_size_height",
      "required": false
    },
    {
      "call": "isNullValFunc_x_x",
      "target": "isNullValPassThru_x_x",
      "required": false
    },
    {
      "call": "quantInterp_x_x",
      "target": "defaultInterp_x_x",
      "required": true
    },
    {
      "call": "isNullValFunc_symbol_shape",
      "target": "isNullValPassThru_symbol_shape",
      "required": false
    },
    {
      "call": "quantInterp_color_fillColor",
      "target": "defaultInterp_color_fillColor",
      "required": true
    }
  ]
}