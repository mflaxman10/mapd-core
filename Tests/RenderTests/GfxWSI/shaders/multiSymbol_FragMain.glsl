layout(location = 0) out vec4 color;

void main() {
  vec4 frag_color = getFragmentColorOrDiscard();
  color = vec4(frag_color.rgb * frag_color.a, frag_color.a);
}
