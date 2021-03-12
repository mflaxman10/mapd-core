layout(location = 0) in float fDepth;
layout(location = 1) in vec3 fColor;

layout(location = 0) out vec4 out_color;

// Using SHOW_WIREFRAME reduces the differences between OpenGL and Vulkan
// Changing it so that bits < 4 returns black removes differences completely
// Without SHOW_WIREFRAME OpenGL becomes non-deterministic
#define SHOW_WIREFRAME 0

void main() {
  // Multiplying in fDepth (which comes from the vertex.z, not the depth buffer)
  // triggers non-determinism in OpenGL, since it introduces differences in the
  // varyings
  vec3 color = fColor * fDepth;
#if SHOW_WIREFRAME == 1
  int bits = bitCount(gl_SampleMaskIn[0]);
  out_color = (bits < 4) ? vec4(color * float(bits) * 0.25, 1.0) : vec4(color, 1.0);
#else
  out_color = vec4(color, 1.0);
#endif
}
