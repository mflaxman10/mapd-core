#include "JSONSchemas.h"

namespace GfxDriver {

namespace {
static const std::string g_builder_schema = R"builder(
{
  "$schema": "http://json-schema.org/draft-04/schema#",
  "$id": "http://omnisci.com/shader_builder_schema.json",
  "title": "Shader Builder Serialization",
  "description": "",
  "type": "object",
  "properties": {
    "baseTemplate": {
      "description": "",
      "type": "string"
    },
    "entryPoint": {
      "description": "Optional name of function to use as the entry point. Defaults to main",
      "type": "string"
    },
    "operators": {
      "type": "array",
      "items": { "$ref": "#/definitions/operator" }
    },
    "subroutines": {
      "type": "array",
      "items": { "$ref": "#/definitions/subroutine" }
    }
  },
  "definitions": {
    "operator": {
      "type": "object",
      "required": [ "name", "string1", "string2", "required" ],
      "properties": {
        "name": {
          "type": "string",
          "description": "The name of the shader template."
        },
        "string1": {
          "type": "string",
          "description": "Operator parameter."
        },
        "string2": {
          "type": "string",
          "description": "Operator parameter."
        },
        "required": {
          "type": "boolean",
          "description": "Is operator success a requirement."
        }
      }
    },
    "subroutine": {
      "type": "object",
      "required": [ "call", "target", "required" ],
      "properties": {
        "call": {
          "type": "string",
          "description": "Function call to replace."
        },
        "target": {
          "type": "string",
          "description": "New function to use."
        },
        "required": {
          "type": "boolean",
          "description": "Is replacement required."
        }
      }
    }
  },
  "required": [
    "baseTemplate"
  ]
}
)builder";
}  // namespace

const std::string& get_shader_builder_schema() {
  return g_builder_schema;
}

}  // namespace GfxDriver