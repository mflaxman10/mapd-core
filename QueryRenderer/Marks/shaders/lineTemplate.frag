// FRAGMENT SHADER

#extension GL_ARB_shader_draw_parameters : require

layout(location = 0) out vec4 finalColor;
layout(location = 1) out uint finalIdA;
layout(location = 2) out uint finalIdB;
layout(location = 3) out int finalTableId;

#define useSSBO <useSSBO>

layout(std140) uniform LINE_FRAG_UBO_TYPE {
  int uTableId;
  int uDataId;
  int uNodeIdx;
};

#define numid <numid>
flat in uint64_t fPrimitiveId;

#define usePerVertColor <usePerVertColor>
#if usePerVertColor == 1
in vec4 fColor;
#else
flat in vec4 fColor;
#endif

#define usePerVertOpacity <usePerVertOpacity>
#if usePerVertOpacity == 1
in float fOpacity;
#else
flat in float fOpacity;
#endif

#define usePerVertStrokeOpacity <usePerVertStrokeOpacity>
#if usePerVertStrokeOpacity == 1
in float fStrokeOpacity;
#else
flat in float fStrokeOpacity;
#endif

// start input data
flat in int fLineJoin;
in vec2 fNormDistCoords;
flat in int fIsCorner;
// end input data

vec4 getFragColor(in vec4 originalColor) {
  return originalColor;
}

void main() {
  if (fIsCorner == 1) {
    if ((fLineJoin == 1 && length(fNormDistCoords) > 1) ||
        (fLineJoin != 1 && fNormDistCoords[0] > 1)) {
      discard;
    }
  }

  // TODO(scb): unpackUint2x32 does not seem to work with the Spir-v toolchain, though it is supported
  // and the generated Spir-V looks reasonable. Bug? See [BE-3514].
  // uvec2 vals = unpackUint2x32(fPrimitiveId);
  // finalIdA = vals[0];
  // finalIdB = vals[1];
  finalIdA = uint32_t(fPrimitiveId);
  finalIdB = uint32_t(uint64_t(fPrimitiveId) >> uint64_t(32));

  vec4 fragColor = getFragColor(fColor);
  finalColor = vec4(fragColor.rgb, fragColor.a * fOpacity * fStrokeOpacity);

  // make sure the output color is premultiplied
  finalColor.rgb *= finalColor.a;
  finalTableId = sign(uTableId) *
                 ((abs(uTableId + 1) << 17) | ((uDataId + 1) << 12) | (uNodeIdx + 1));
}
