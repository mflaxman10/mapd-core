// FRAGMENT SHADER

// inputs
layout(location = 0) flat in uint64_t fRowId;

#define usePerVertColor <usePerVertColor>
#if usePerVertColor == 1
layout(location = 1) in vec4 fColor;
#else
layout(location = 1) flat in vec4 fColor;
#endif

#define usePerVertOpacity <usePerVertOpacity>
#if usePerVertOpacity == 1
layout(location = 2) in float fOpacity;
#else
layout(location = 2) flat in float fOpacity;
#endif

#define usePerVertFillOpacity <usePerVertFillOpacity>
#if usePerVertFillOpacity == 1
layout(location = 3) in float fFillOpacity;
#else
layout(location = 3) flat in float fFillOpacity;
#endif

void maybeDiscard() {}

vec4 getFragmentColorOrDiscard() {
  return vec4(fColor.rgb, fColor.a * fOpacity * fFillOpacity);
}
