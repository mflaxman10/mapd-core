// VERTEX SHADER
#extension GL_ARB_shader_draw_parameters : require

#include <Marks/typeDefines.glsl>
#include <Marks/coordConvertSubroutines.glsl>

#define inTx <inTxType>
#define inTxEnum <inTxEnum>
#define outTx <outTxType>
#define outTxEnum <outTxEnum>

#define inTy <inTyType>
#define inTyEnum <inTyEnum>
#define outTy <outTyType>
#define outTyEnum <outTyEnum>

in inTx x;
in inTy y;

// viewport data
struct Viewport {
  int x;
  int y;
  int width;
  int height;
};

layout(<uniformBufferMemoryLayout>, binding = 0) uniform SHARED_VIEWPORT_UBO {
  Viewport viewport;
};

layout(<uniformBufferMemoryLayout>) uniform POLY_COUNT_VERT_UBO_TYPE {
  mat3x2 uViewProjMatrix;
};

double projectx(in double x) {
  return x;
}
double projecty(in double y) {
  return y;
}
double getx(in double x) {
  return x;
}
double gety(in double y) {
  return y;
}

void main() {
  // For counting we can ignore z
  gl_Position =
      vec4(float(getx(projectx(x))) * uViewProjMatrix[0][0] + uViewProjMatrix[2][0],
           float(gety(projecty(y))) * uViewProjMatrix[1][1] + uViewProjMatrix[2][1],
           0.5,
           1.0);
}
