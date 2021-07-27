// FRAGMENT SHADER
#extension GL_ARB_shader_draw_parameters : require

#include <Outputs/output_ID.glsl>

layout(location = 0) out vec4 finalColor;

#define useSSBO <useSSBO>

#define usePerVertColor <usePerVertColor>
#define usePerVertOpacity <usePerVertOpacity>
#define usePerVertStrokeOpacity <usePerVertStrokeOpacity>

// start input data
layout(location = 0) flat in uint64_t fPrimitiveId;
// location 1 reserved for accumIdx injection
layout(location = 2) in vec2 fNormDistCoords;
#if usePerVertColor == 1
layout(location = 3) in vec4 fColor;
#else
layout(location = 3) flat in vec4 fColor;
#endif
#if usePerVertOpacity == 1
layout(location = 4) in float fOpacity;
#else
layout(location = 4) flat in float fOpacity;
#endif
#if usePerVertStrokeOpacity == 1
layout(location = 5) in float fStrokeOpacity;
#else
layout(location = 5) flat in float fStrokeOpacity;
#endif
// end input data

vec4 getFragColor(in vec4 originalColor) {
  return originalColor;
}

void main() {
  // clip round joint, avoiding sqrt
  if (dot(fNormDistCoords, fNormDistCoords) > 1.0) {
    discard;
  }

  vec4 fragColor = getFragColor(fColor);
  finalColor = vec4(fragColor.rgb, fragColor.a * fOpacity * fStrokeOpacity);

  // make sure the output color is premultiplied
  finalColor.rgb *= finalColor.a;

  writeOutput_ID(fPrimitiveId);
}
