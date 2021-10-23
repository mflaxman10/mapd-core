in vec3 in_position;

layout(<uniformBufferMemoryLayout>) uniform PPLL_TEST_UBO_TYPE {
  mat4 viewTM;
};

layout(std430) buffer PPLL_TEST_SSBO_TYPE {
    vec4 sphereData[];
};

void main() {
  vec4 data = sphereData[gl_InstanceID];
  vec4 pos = vec4(in_position.x * data.w + data.x,
                  in_position.y * data.w + data.y,
                  in_position.z * data.w + data.z,
                  1.0);
  gl_Position = viewTM * pos;
}
