// GEOMETRY SHADER
#include <Marks/fastSymbolDefines.glsl>
// do not reorder includes
#include <Marks/fastSymbolUtils.glsl>

layout(points) in;
layout(triangle_strip, max_vertices = 4) out;

#define doAccumIndex <doAccumIndex>
#define useUangle <useUangle>

layout(location = 0) flat in uint64_t gId[];

layout(location = 1) flat in vec4 gFillColor[];
layout(location = 2) flat in vec4 gStrokeColor[];
layout(location = 3) flat in float gStrokeWidth[];

layout(location = 4) flat in uint gShapeType[];
layout(location = 5) flat in vec2 gPointSize[];
#if useUangle == 0
layout(location = 6) flat in float gAngle[];
#endif // useUangle

#if doAccumIndex == 1
in int gAccumIdx[];
#endif

layout(std140) uniform FAST_SYMBOL_GEOM_UBO_TYPE {
  float uPivotx;
  float uPivoty;
  mat3x2 uVPmatrix;
  float uInvWidth;
  float uInvHeight;
#if useUangle == 1
  float uSinAngle;
  float uCosAngle;
#endif // useUangle
};

layout(location = 0) flat out uint64_t fId;
#if doAccumIndex == 1
layout(location = 1) flat out int accumIdx;
#endif
layout(location = 2) out vec2 fUV;
layout(location = 3) flat out int fSegmentCount;
layout(location = 4) flat out int fSymbolFlags;
layout(location = 5) flat out float fPointSize;

layout(location = 6) flat out vec4 fFillColor;
layout(location = 7) flat out vec4 fStrokeColor;
layout(location = 8) flat out float fStrokeWidth;
layout(location = 9) flat out float fApproxMaxCoverage;
layout(location = 10) flat out vec2 fSymbolVerts[MAX_SYMBOL_VERTS];

void processVertex() {
  vec2 pointSize = gPointSize[0];

  // Grow the point slightly in order to guarantee there are no subpixel gaps between the
  // points when rendering binned heatmaps
  pointSize += 0.1;

  float maxSize = max(pointSize.x, pointSize.y);
  float useStrokeWidth = ceil(gStrokeWidth[0]);

  // determine the approximate maximum pixel coverage for the symbol. This is needed
  // for sizes < 1.0
  // TODO: incorporate stroke width?
  fApproxMaxCoverage = min(1.0, pointSize.x) * min(1.0, pointSize.y);

  // always round up otherwise we'll lose strokes that are < 0.5 pixels
  // on shapes that abut the edge of the quad
  fPointSize = maxSize + useStrokeWidth;

  float d = 1.0 / fPointSize;
  vec2 scale = pointSize * d;

  getShapeData(gShapeType[0],
               scale,
               fPointSize,
               pointSize,
               fSymbolVerts,
               fSegmentCount,
               fSymbolFlags);

  fStrokeWidth = useStrokeWidth;
  fFillColor = gFillColor[0];
  fStrokeColor = gStrokeColor[0];
  fId = gId[0];

#if doAccumIndex == 1
  accumIdx = gAccumIdx[0];
#endif

#if useUangle == 0
  float sin_angle = sin(-gAngle[0]);
  float cos_angle = cos(-gAngle[0]);
  mat2 rot_tm = mat2(cos_angle, -sin_angle, sin_angle, cos_angle);
#else // useUangle
  mat2 rot_tm = mat2(uCosAngle, -uSinAngle, uSinAngle, uCosAngle);
#endif

  vec2 size = vec2(fPointSize * uInvWidth, fPointSize * uInvHeight);

  vec2 raw_pos = gl_in[0].gl_Position.xy;
  vec2 pos = vec2((uVPmatrix[0][0] * raw_pos.x) + uVPmatrix[2][0],
                  (uVPmatrix[1][1] * raw_pos.y) + uVPmatrix[2][1]);

  // Emit billboard vertices
  float pivot_y = gShapeType[0] == WEDGE ? uPivoty + 0.3333 : uPivoty;
  vec2 pivot = vec2((uPivotx * 2.0) * (fPointSize - fStrokeWidth) * uInvWidth,
                    (pivot_y * 2.0) * (fPointSize - fStrokeWidth) * uInvHeight);

  fUV = vec2(0.0, 0.0);
  gl_Position = vec4((vec2(-size.x, -size.y) + pivot) * rot_tm + pos, 0.0, 1.0);
  EmitVertex();

  fUV = vec2(1.0, 0.0);
  gl_Position = vec4((vec2(size.x, -size.y) + pivot) * rot_tm + pos, 0.0, 1.0);
  EmitVertex();

  fUV = vec2(0.0, 1.0);
  gl_Position = vec4((vec2(-size.x, size.y) + pivot) * rot_tm + pos, 0.0, 1.0);
  EmitVertex();

  fUV = vec2(1.0, 1.0);
  gl_Position = vec4((vec2(size.x, size.y) + pivot) * rot_tm + pos, 0.0, 1.0);
  EmitVertex();

  EndPrimitive();
}

void main() {
  // Check for garbage vertex sentinal
  if (gShapeType[0] >= NUM_SYMBOL_TYPES) {
    EndPrimitive();
    return;
  }
  processVertex();
}
