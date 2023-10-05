{
  "baseTemplate": "Marks/fastSymbolTemplate_passthru.vert",
  "operators": [
    {
      "name": "kReplaceFirstTag",
      "string1": "computeX",
      "string2": "2",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "computeY",
      "string2": "2",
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
      "string1": "VertexProperties",
      "string2": "layout (location = 0) in double yc;\nlayout (location = 1) in int64_t width;\nlayout (location = 2) in int64_t shape;\nlayout (location = 3) in double xc;\nlayout (location = 4) in int64_t angle;\nlayout (location = 5) in int64_t key;\nlayout (location = 6) in int64_t height;\nlayout (location = 7) in int64_t id;\nlayout (location = 8) in int64_t fillColor;\n",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "UniformProperties",
      "string2": "FAST_SYMBOL_VERT_UBO_TYPE {\n  int angleUnit;\n  float fillOpacity;\n  uint64_t invalidKey;\n  float opacity;\n  vec4 strokeColor;\n  float strokeOpacity;\n  float strokeWidth;\n  float x;\n  float x2;\n  float y;\n  float y2;\n}",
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
      "string1": "inTstrokeColorType",
      "string2": "vec4",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTstrokeColorEnum",
      "string2": "FLOAT_VEC4",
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
      "string2": "FLOAT_VEC4",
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
      "string1": "inTheightType",
      "string2": "int64_t",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTheightEnum",
      "string2": "INT64_ARB",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTheightType",
      "string2": "int",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTheightEnum",
      "string2": "INT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTangleUnitType",
      "string2": "int",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTangleUnitEnum",
      "string2": "INT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTangleUnitType",
      "string2": "int",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTangleUnitEnum",
      "string2": "INT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTangleType",
      "string2": "int64_t",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTangleEnum",
      "string2": "INT64_ARB",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTangleType",
      "string2": "int",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTangleEnum",
      "string2": "INT",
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
      "string2": "FLOAT",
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
      "string2": "FLOAT",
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
      "string2": "FLOAT",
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
      "string2": "FLOAT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTx2Type",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTx2Enum",
      "string2": "FLOAT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTx2Type",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTx2Enum",
      "string2": "FLOAT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTxcType",
      "string2": "double",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTxcEnum",
      "string2": "DOUBLE",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTxcType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTxcEnum",
      "string2": "FLOAT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTshapeType",
      "string2": "int64_t",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTshapeEnum",
      "string2": "INT64_ARB",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTshapeType",
      "string2": "uint",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTshapeEnum",
      "string2": "UNSIGNED_INT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTxType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTxEnum",
      "string2": "FLOAT",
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
      "string2": "FLOAT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTwidthType",
      "string2": "int64_t",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTwidthEnum",
      "string2": "INT64_ARB",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTwidthType",
      "string2": "int",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTwidthEnum",
      "string2": "INT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTyType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTyEnum",
      "string2": "FLOAT",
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
      "string2": "FLOAT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTy2Type",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTy2Enum",
      "string2": "FLOAT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTy2Type",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTy2Enum",
      "string2": "FLOAT",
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
      "string1": "inTycType",
      "string2": "double",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTycEnum",
      "string2": "DOUBLE",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTycType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTycEnum",
      "string2": "FLOAT",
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
      "string1": "useUyc",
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
      "string1": "useUshape",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUxc",
      "string2": "0",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUangle",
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
      "string1": "useUheight",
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
      "string1": "useUfillColor",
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
      "string1": "useUy2",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUy",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUx",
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
      "string1": "useUstrokeWidth",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUangleUnit",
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
      "string1": "useUstrokeColor",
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
      "string1": "getangle",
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
            "string2": "symbol_angle_angle",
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
      "string1": "getangle(angle)",
      "string2": "evalQuantitativeScale_symbol_angle_angle(domainType_symbol_angle_angle(angle))",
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
      "string1": "getxc",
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
            "string2": "x_xc",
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
      "string1": "getxc(projectxc(xc))",
      "string2": "evalQuantitativeScale_x_xc(xc)",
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
      "string1": "projectx(x)",
      "string2": "x",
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
    },
    {
      "name": "kReplaceAll",
      "string1": "projecty(y)",
      "string2": "y",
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
      "string1": "getyc",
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
            "string2": "y_yc",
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
      "string1": "getyc(projectyc(yc))",
      "string2": "evalQuantitativeScale_y_yc(yc)",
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
      "call": "transformfillColorToRGB",
      "target": "transformRGBtoRGB",
      "required": true
    },
    {
      "call": "quantInterp_color_fillColor",
      "target": "defaultInterp_color_fillColor",
      "required": true
    },
    {
      "call": "quantTransform_y_yc",
      "target": "passThruTransform_y_yc",
      "required": true
    },
    {
      "call": "isNullValFunc_symbol_angle_angle",
      "target": "isNullValPassThru_symbol_angle_angle",
      "required": false
    },
    {
      "call": "quantInterp_y_yc",
      "target": "defaultInterp_y_yc",
      "required": true
    },
    {
      "call": "isNullValFunc_color_fillColor",
      "target": "isNullValPassThru_color_fillColor",
      "required": false
    },
    {
      "call": "isNullValFunc_y_yc",
      "target": "isNullValPassThru_y_yc",
      "required": false
    },
    {
      "call": "isNullValFunc_symbol_size_width",
      "target": "isNullValPassThru_symbol_size_width",
      "required": false
    },
    {
      "call": "isNullValFunc_symbol_shape",
      "target": "isNullValPassThru_symbol_shape",
      "required": false
    },
    {
      "call": "quantInterp_x_xc",
      "target": "defaultInterp_x_xc",
      "required": true
    },
    {
      "call": "quantTransform_x_xc",
      "target": "passThruTransform_x_xc",
      "required": true
    },
    {
      "call": "isNullValFunc_x_xc",
      "target": "isNullValPassThru_x_xc",
      "required": false
    },
    {
      "call": "quantTransform_symbol_angle_angle",
      "target": "passThruTransform_symbol_angle_angle",
      "required": true
    },
    {
      "call": "quantInterp_symbol_angle_angle",
      "target": "defaultInterp_symbol_angle_angle",
      "required": true
    },
    {
      "call": "isNullValFunc_symbol_size_height",
      "target": "isNullValPassThru_symbol_size_height",
      "required": false
    },
    {
      "call": "quantTransform_color_fillColor",
      "target": "passThruTransform_color_fillColor",
      "required": true
    }
  ]
}