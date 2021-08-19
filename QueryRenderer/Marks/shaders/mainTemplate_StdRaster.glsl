//
// main implementation for standard rasterization (mainTemplate_StdRaster.glsl)
//
layout(location = 0) out vec4 color;

void main(void) {
  vec4 frag_color = getFragmentColorOrDiscard();
  color = vec4(frag_color.rgb * frag_color.a, frag_color.a);
  writeOutput_ID(fRowId);
}
