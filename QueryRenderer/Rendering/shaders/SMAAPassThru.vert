#version 450 core

in vec2 pos;
in vec2 texcoord;

out vec2 fTexCoord;

layout(std140) uniform SMAA_PASS_THRU_VERT_UBO_TYPE {
  vec4 SMAA_RT_METRICS_vert;
};

void main(void)
{
    fTexCoord = texcoord;
    gl_Position = vec4(pos.xy * SMAA_RT_METRICS_vert.xy * 2 - 1, 0.5, 1.0);
}
