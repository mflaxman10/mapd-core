// FRAGMENT SHADER
#version 450 core

layout(location = 0) out vec4 outColor;

uniform sampler2D colorTex;

void main() {
  vec4 inColor = texelFetch(colorTex, ivec2(gl_FragCoord.xy), 0);
  if (inColor.a > 0.0 && inColor.a < 1.0) {
    inColor.rgb /= inColor.a;
  
  outColor = inColor;
}
