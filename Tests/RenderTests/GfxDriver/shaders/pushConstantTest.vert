in vec2 in_position;

#if IS_OPENGL_DRIVER
layout(std140) uniform PUSH_CONSTANTS {
#else
layout(push_constant) uniform PUSH_CONSTANTS {
#endif
  uint32_t index;
} pushConstants;

const float offsets[5] = float[5](-0.6667, -0.3333, 0.0, 0.3333, 0.6667);

void main() {
  gl_Position = vec4(in_position.x + offsets[pushConstants.index], in_position.y, 0.5, 1.0);
}
