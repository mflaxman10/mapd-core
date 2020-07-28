layout(location = 0) out vec4 color;

layout(std140) uniform DRAW_FULLSCREEN_FRAG_UBO_TYPE {
  vec2 imageSize;
};

void main() {
  color = vec4(gl_FragCoord.x / imageSize.x, gl_FragCoord.y / imageSize.y, 0.0, 1.0);
}
