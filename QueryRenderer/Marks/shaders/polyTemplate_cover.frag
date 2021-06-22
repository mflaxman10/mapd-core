// FRAGMENT SHADER

layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out int tableId;

#define numid <numid>

layout(<uniformBufferMemoryLayout>) uniform POLY_FRAG_UBO_TYPE {
  int uTableId;
  int uDataId;
  int uNodeIdx;
};

layout(location = 0) flat in uint64_t fPrimitiveId;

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

void main() {
    // TODO(croot): do some kind of temporary anti-aliasing?
    color = vec4(fColor.rgb, fColor.a * fOpacity * fFillOpacity);
    // make sure the color is premultipled
    color.rgb *= color.a;

    // TODO(scb): unpackUint2x32 does not seem to work with the Spir-v toolchain, though it is supported
    // and the generated Spir-V looks reasonable. Bug? See [BE-3514].
    // uvec2 vals = unpackUint2x32(fPrimitiveId);
    // idA = vals[0];
    // idB = vals[1];
    idA = uint32_t(fPrimitiveId);
    idB = uint32_t(uint64_t(fPrimitiveId) >> uint64_t(32));

    tableId = sign(uTableId) * ((abs(uTableId + 1) << 17) | ((uDataId + 1) << 12) | (uNodeIdx + 1));
}
