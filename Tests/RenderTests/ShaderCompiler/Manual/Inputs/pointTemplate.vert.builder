{
  "baseTemplate": "Marks/pointTemplate.vert",
  "operators": [
    {
      "name": "kReplaceFirstTag",
      "string1": "VertexOutputs",
      "string2": "FragShaderInputs {\n  layout (location = 0) flat vec4 fColor;\n  layout (location = 2) flat float fPointSize;\n  layout (location = 3) flat uint64_t fRowId;\n}",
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
      "string2": "layout (location = 0) in int64_t key;\nlayout (location = 1) in int64_t id;\nlayout (location = 2) in double y;\nlayout (location = 3) in double x;\n",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "UniformProperties",
      "string2": "POINT_VERT_UBO_TYPE {\n  vec4 fillColor;\n  float fillOpacity;\n  uint64_t invalidKey;\n  float opacity;\n  float size;\n  mat3x2 uViewProjMatrix;\n}",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "isMultiSampling",
      "string2": "1",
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
      "string1": "inTfillColorType",
      "string2": "vec4",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTfillColorEnum",
      "string2": "FLOAT_VEC4",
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
      "string1": "inTsizeType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "inTsizeEnum",
      "string2": "FLOAT",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTsizeType",
      "string2": "float",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "outTsizeEnum",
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
      "string1": "useUfillOpacity",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUsize",
      "string2": "1",
      "required": false
    },
    {
      "name": "kReplaceFirstTag",
      "string1": "useUfillColor",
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
    }
  ],
  "subroutines": [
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
      "call": "transformfillColorToRGB",
      "target": "transformRGBtoRGB",
      "required": true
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