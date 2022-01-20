layout(location = 0) out vec4 colorSample;

#if IS_OPENGL_DRIVER == 1
layout(std140) uniform SEPARATE_MS_PASS_PUSH_CONSTANTS {
#else // IS_OPENGL_DRIVER
layout(push_constant) uniform SEPARATE_MS_PASS_PUSH_CONSTANTS {
#endif // IS_OPENGL_DRIVER
  uint32_t sampleIndex;
} pushConstants;

uniform sampler2DMS colorTex;

void main(void)
{
  ivec2 coord = ivec2(gl_FragCoord.xy);
  colorSample = texelFetch(colorTex, coord, int(pushConstants.sampleIndex));
}
