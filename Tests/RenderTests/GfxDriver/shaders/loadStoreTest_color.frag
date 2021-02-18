#include "DriverTests/testUtils.glsl"

layout(location = 0) out vec4 densityColor;
layout(location = 1) out vec4 stdDevColor;

layout(r32ui) uniform restrict readonly uimage2D pixelCounter;
layout(r32ui) uniform restrict readonly uimage2D extents;

vec4 getDensityColor(in uint count) {
  float fmax = float(imageLoad(extents, ivec2(1, 0)).r);
  float fcount = float(count);
  float opacity_scale = 1.0 / fmax;
  return transformHSLtoRGB(vec4(fcount, 1.0, 0.5, fcount * opacity_scale));
}

vec4 getStdDevColor(in uint count) {
  float numPixels = float(imageLoad(extents, ivec2(3, 0)).r);
  float mean = float(imageLoad(extents, ivec2(2, 0)).r) / numPixels;
  float variance = float(imageLoad(extents, ivec2(4, 0)).r) / numPixels;
  float stddev = sqrt(variance);
  float fmin = float(imageLoad(extents, ivec2(0, 0)).r);
  float fmax = float(imageLoad(extents, ivec2(0, 1)).r);

  return vec4(stddev / float(count));
}

void main() {
  uint count = imageLoad(pixelCounter, ivec2(gl_FragCoord.xy)).r;
  if (count > 0) {
    densityColor = getDensityColor(count);
    stdDevColor = getStdDevColor(count);
  } else {
    densityColor = vec4(0);
    stdDevColor = vec4(0);
  }
}
