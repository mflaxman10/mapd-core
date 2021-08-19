// FRAGMENT SHADER
#extension GL_ARB_shader_draw_parameters : require

#define useSSBO <useSSBO>

#define usePerVertColor <usePerVertColor>
#define usePerVertOpacity <usePerVertOpacity>
#define usePerVertStrokeOpacity <usePerVertStrokeOpacity>

// start input data
layout(location = 0) flat in uint64_t fRowId;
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

void maybeDiscard() {
  // clip round joint, avoiding sqrt
  if (dot(fNormDistCoords, fNormDistCoords) > 1.0) {
    discard;
  }
}

vec4 getFragmentColorOrDiscard() {
  maybeDiscard();
  return vec4(fColor.rgb, fColor.a * fOpacity * fStrokeOpacity);
}
