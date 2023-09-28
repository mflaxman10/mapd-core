layout (location = 0) in PerVertexData {
  vec4 color;
} f_in;

layout (location = 0) out vec4 fColor;

void main() {
  fColor = f_in.color;
}
