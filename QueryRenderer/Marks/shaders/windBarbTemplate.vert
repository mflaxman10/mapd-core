// VERTEX SHADER
#include <Marks/typeDefines.glsl>
#include <Utils/colorConvertSubroutines.glsl>
#include <Marks/coordConvertSubroutines.glsl>

#define NUM_BARB_TYPES <numBarbTypes>

// Color conversion stubs
vec4 transformfillColorToRGB(in vec4 c) { return c; }
vec4 transformstrokeColorToRGB(in vec4 c) { return c; }
vec4 unpackfillColor(in uint c) { return vec4(0); }
vec4 unpackstrokeColor(in uint c) { return vec4(0); }

// Input RenderProperties
#define useUx <useUx>
#define inTx <inTxType>
#define inTxEnum <inTxEnum>
#define outTx <outTxType>
#define outTxEnum <outTxEnum>

#define useUy <useUy>
#define inTy <inTyType>
#define inTyEnum <inTyEnum>
#define outTy <outTyType>
#define outTyEnum <outTyEnum>

#define useUsize <useUsize>
#define inTsize <inTsizeType>
#define inTsizeEnum <inTsizeEnum>
#define outTsize <outTsizeType>
#define outTsizeEnum <outTsizeEnum>

#define useUspeed <useUspeed>
#define inTspeed <inTspeedType>
#define inTspeedEnum <inTspeedEnum>
#define outTspeed <outTspeedType>
#define outTspeedEnum <outTspeedEnum>

#define useUopacity <useUopacity>
#define inTopacity <inTopacityType>
#define inTopacityEnum <inTopacityEnum>
#define outTopacity <outTopacityType>
#define outTopacityEnum <outTopacityEnum>

#define useUdirection <useUdirection>
#define inTdirection <inTdirectionType>
#define inTdirectionEnum <inTdirectionEnum>
#define outTdirection <outTdirectionType>
#define outTdirectionEnum <outTdirectionEnum>

#define useUanchorScale <useUanchorScale>
#define inTanchorScale <inTanchorScaleType>
#define inTanchorScaleEnum <inTanchorScaleEnum>
#define outTanchorScale <outTanchorScaleType>
#define outTanchorScaleEnum <outTanchorScaleEnum>

#define useUfillColor <useUfillColor>
#define inTfillColor <inTfillColorType>
#define inTfillColorEnum <inTfillColorEnum>
#define outTfillColor <outTfillColorType>
#define outTfillColorEnum <outTfillColorEnum>

#define useUstrokeColor <useUstrokeColor>
#define inTstrokeColor <inTstrokeColorType>
#define inTstrokeColorEnum <inTstrokeColorEnum>
#define outTstrokeColor <outTstrokeColorType>
#define outTstrokeColorEnum <outTstrokeColorEnum>

#define useUstrokeWidth <useUstrokeWidth>
#define inTstrokeWidth <inTstrokeWidthType>
#define inTstrokeWidthEnum <inTstrokeWidthEnum>
#define outTstrokeWidth <outTstrokeWidthType>
#define outTstrokeWidthEnum <outTstrokeWidthEnum>

#define numid <numid>

#define useKey <useKey>
#define useUkey <useUkey>

#if useUx == 0
in inTx x;
#endif

#if useUy == 0
in inTy y;
#endif

#if useUsize == 0
in inTsize size;
#endif

#if useUspeed == 0
in inTspeed speed;
#endif

#if useUdirection == 0
in inTdirection direction;
#endif

#if useUanchorScale == 0
in inTanchorScale anchorScale;
#endif

#if useUopacity == 0
in inTopacity opacity;
#endif

#if useUfillColor == 0
in inTfillColor fillColor;
#endif

#if useUstrokeColor == 0
in inTstrokeColor strokeColor;
#endif

#if useUstrokeWidth == 0
in inTstrokeWidth strokeWidth;
#endif

#if numid >= 1
in int64_t id;
#endif
#if numid >= 2
in int64_t id1;
#endif
#if numid >= 3
in int64_t id2;
#endif

#if useKey == 1
#if useUkey == 0
in int64_t key;
#endif
#endif

struct Viewport {
  int x;
  int y;
  int width;
  int height;
};

layout(std430, binding = 0) uniform SHARED_VIEWPORT_UBO {
  Viewport viewport;
};

layout(std430) uniform WIND_BARB_VERT_UBO_TYPE {
  bool quantizeDirection; // Quantize to 36 compass headings

#if useUx == 1
  inTx x;
#endif
  uint64_t x_ExpScale;

#if useUy == 1
  inTy y;
#endif
  uint64_t y_ExpScale;

#if useUsize == 1
  inTsize size;
#endif
  uint64_t size_ExpScale;

#if useUspeed == 1
  inTspeed speed;
#endif
  uint64_t speed_ExpScale;

#if useUdirection == 1
  inTdirection direction;
#endif
  uint64_t direction_ExpScale;

#if useUanchorScale == 1
  inTanchorScale anchorScale;
#endif
  uint64_t anchorScale_ExpScale;

#if useUopacity == 1
  inTopacity opacity;
#endif
  uint64_t opacity_ExpScale;

#if useUfillColor == 1
  inTfillColor fillColor;
#endif
  uint64_t fillColor_ExpScale;

#if useUstrokeColor == 1
  inTstrokeColor strokeColor;
#endif
  uint64_t strokeColor_ExpScale;

#if useUstrokeWidth == 1
  inTstrokeWidth strokeWidth;
#endif
  uint64_t strokeWidth_ExpScale;

#if numid > 1
  int id_offsets[numid - 1];
#endif

#if useKey == 1
#if useUkey == 1
  int64_t key;
#endif
  int64_t invalidKey;
#endif
};

outTx getx(in inTx x) {
#if inTxEnum == outTxEnum
  return x;
#else
  return outTx(x);
#endif
}

outTy gety(in inTy y) {
#if inTyEnum == outTyEnum
  return y;
#else
  return outTy(y);
#endif
}

outTsize getsize(in inTsize size) {
#if inTsizeEnum == outTsizeEnum
  return size;
#else
  return outTsize(size);
#endif
}

outTspeed getspeed(in inTspeed speed) {
#if inTspeedEnum == outTspeedEnum
  return speed;
#else
  return outTspeed(speed);
#endif
}

outTdirection getdirection(in inTdirection direction) {
#if inTdirectionEnum == outTdirectionEnum
  return direction;
#else
  return outTdirection(direction);
#endif
}

outTanchorScale getanchorScale(in inTanchorScale anchorScale) {
#if inTanchorScaleEnum == outTanchorScaleEnum
  return anchorScale;
#else
  return outTanchorScale(anchorScale);
#endif
}

outTopacity getopacity(in inTopacity opacity) {
#if inTopacityEnum == outTopacityEnum
  return opacity;
#else
  return outTopacity(opacity);
#endif
}

outTfillColor getfillColor(in inTfillColor fillColor) {
#if (inTfillColorEnum == INT || inTfillColorEnum == UNSIGNED_INT) && \
    outTfillColorEnum == FLOAT_VEC4
  return unpackfillColor(fillColor);
#elif inTfillColorEnum == INT64_ARB || inTfillColorEnum == UNSIGNED_INT64_ARB
  return unpackfillColor(uint(fillColor));
#else
  return fillColor;
#endif
}

outTstrokeColor getstrokeColor(in inTstrokeColor strokeColor) {
#if (inTstrokeColorEnum == INT || inTstrokeColorEnum == UNSIGNED_INT) && \
    outTstrokeColorEnum == FLOAT_VEC4
  return unpackstrokeColor(strokeColor);
#elif inTstrokeColorEnum == INT64_ARB || inTstrokeColorEnum == UNSIGNED_INT64_ARB
  return unpackstrokeColor(uint(strokeColor));
#else
  return strokeColor;
#endif
}

outTstrokeWidth getstrokeWidth(in inTstrokeWidth strokeWidth) {
#if inTstrokeWidthEnum == outTstrokeWidthEnum
  return strokeWidth;
#else
  return outTstrokeWidthEnum(strokeWidth);
#endif
}

inTx projectx(in inTx x) {
  return x;
}

inTy projecty(in inTy y) {
  return y;
}

layout(location = 0) flat out uint64_t gRowId;
layout(location = 1) flat out float gPointSize;
layout(location = 2) flat out vec4 gFillColor;
layout(location = 3) flat out vec4 gStrokeColor;
layout(location = 4) flat out float gStrokeWidth;
layout(location = 5) flat out uint gBarbId; // mapped from speed
#if useUdirection == 0
layout(location = 6) flat out float gDirection;
#endif
layout(location = 7) flat out float gAnchorScale;

void processEmptyVertex() {
  gl_Position = vec4(-10, -10, -10, 0);
  // Use NUM_BARB_TYPES as a dead vertex sentinel
  gBarbId = NUM_BARB_TYPES;
}

// Grow primitive slightly to avoid multi-sampling issues at the edges
// This is compensated in the fragment shader which shrinks the circle diameter
// by 2 pixels
const float kMultiSamplingSizePad = 2.0;

void processVertex() {
  float speed = float(getspeed(speed));
  gBarbId = clamp(uint(round(speed / 5.0)), 0, NUM_BARB_TYPES - 1);

  float finalxPos = float(getx(projectx(x)));
  float finalyPos = float(gety(projecty(y)));

  float pointSize = float(getsize(size));
  if (pointSize < 0.1) {
    gBarbId = NUM_BARB_TYPES;
    return;
  }

#if IS_MULTISAMPLING == 1
  float pointSize += kMultiSamplingSizePad;
#endif
  gPointSize = pointSize;

  gl_Position = vec4(finalxPos, finalyPos, 0.0, 1.0);

#if useUdirection == 0
  gDirection = float(getdirection(direction));
  if (quantizeDirection) {
    gDirection = float((int(gDirection) + 5) / 10) * 10.0;
  }
  gDirection = radians(gDirection);
#endif // useUdirection

  // limit anchor size so it doesn't cross billboard edge
  gAnchorScale = clamp(float(getanchorScale(anchorScale)), 0.0, 1.0) * 0.1;

  gFillColor = transformfillColorToRGB(getfillColor(fillColor));
  float out_opacity = float(getopacity(opacity));
  gFillColor.a *= out_opacity;

  gStrokeColor = transformstrokeColorToRGB(getstrokeColor(strokeColor));
  gStrokeColor.a *= out_opacity;

  gStrokeWidth = float(getstrokeWidth(strokeWidth));
}

void main() {
#if useKey == 1
  if (key != invalidKey) {
    processVertex();
  } else {
    processEmptyVertex();
  }
#else
  processVertex();
#endif  // useKey

  // ids from queries go from 0 to numrows-1, but since we're storing
  // the ids as unsigned ints, and there isn't a way to specify the
  // clear value for secondary buffers, we need to account for that
  // offset here
#if numid >= 1
  gRowId = uint64_t(id + 1);
#endif
#if numid >= 2
  int total_bitshift = id_offsets[0];
  gRowId = (uint64_t(id1 + 1) << total_bitshift) | gRowId;
#endif
#if numid >= 3
  total_bitshift += id_offsets[1];
  gRowId = (uint64_t(id2 + 1) << total_bitshift) | gRowId;
#endif
}
