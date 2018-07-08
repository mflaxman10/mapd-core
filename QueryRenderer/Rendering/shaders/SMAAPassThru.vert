#version 450 core

in vec2 pos;
in vec2 texcoord;

out vec2 fTexCoord;

uniform vec4 SMAA_RT_METRICS;

void main(void)
{
    fTexCoord = texcoord;
    gl_Position = vec4(pos.xy * SMAA_RT_METRICS.xy * 2 - 1, 0.5, 1.0);
}
