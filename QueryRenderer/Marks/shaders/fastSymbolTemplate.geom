// GEOMETRY SHADER
#include <Marks/fastSymbolDefines.glsl>
// do not reorder includes
#include <Marks/fastSymbolUtils.glsl>

layout(points) in;
layout(triangle_strip, max_vertices = 4) out;

#define doAccumIndex <doAccumIndex>
#define useUangle <useUangle>
#define doHeatmapEdgePad <doHeatmapEdgePad>

layout(location = 0) flat in uint64_t gId[];
#if doAccumIndex == 1
layout(location = 1) in int gAccumIdx[];
#endif
layout(location = 2) flat in vec4 gFillColor[];
layout(location = 3) flat in vec4 gStrokeColor[];
layout(location = 4) flat in float gStrokeWidth[];
layout(location = 5) flat in uint gShapeType[];
layout(location = 6) flat in vec2 gPointSize[];
#if useUangle == 0
layout(location = 7) flat in float gAngle[];
#endif // useUangle

layout(std140) uniform FAST_SYMBOL_GEOM_UBO_TYPE {
  float uPivotx;
  float uPivoty;
  mat3x2 uVPmatrix;
  float uInvViewportWidth;
  float uInvViewportHeight;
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
  vec2 point_size = gPointSize[0];

  // Grow the point slightly in order to guarantee there are no subpixel gaps between the
  // points when rendering binned heatmaps
#if doHeatmapEdgePad == 1
  point_size += 0.1;
#endif // doHeatmapEdgePad

  float max_size = max(point_size.x, point_size.y);
  float out_stroke_width = gStrokeWidth[0];

  // determine the approximate maximum pixel coverage for the symbol. This is needed
  // for sizes < 1.0
  // TODO: incorporate stroke width?
  float out_approx_max_coverage = min(1.0, point_size.x) * min(1.0, point_size.y);

  // always round up otherwise we'll lose strokes that are < 0.5 pixels
  // on shapes that abut the edge of the quad
  float out_point_size = max_size + ceil(out_stroke_width);

#if useUangle == 0
  float sin_angle = sin(-gAngle[0]);
  float cos_angle = cos(-gAngle[0]);
  mat2 rot_tm = mat2(cos_angle * uInvViewportWidth, -sin_angle * uInvViewportWidth,
                     sin_angle * uInvViewportHeight, cos_angle * uInvViewportHeight);
#else // useUangle
  mat2 rot_tm = mat2(uCosAngle * uInvViewportWidth, -uSinAngle * uInvViewportWidth,
                     uSinAngle * uInvViewportHeight, uCosAngle * uInvViewportHeight);
#endif

  vec2 raw_pos = gl_in[0].gl_Position.xy;
  vec2 pos = vec2((uVPmatrix[0][0] * raw_pos.x) + uVPmatrix[2][0],
                  (uVPmatrix[1][1] * raw_pos.y) + uVPmatrix[2][1]);

  // pivot for wedge is offset 30%, however we need to adjust this back 1/4 of the billboard pixel
  // pad (2 pixels total = 1 pixel per edge, but pivot_y get multiplied by 2 in the next step so 0.5)
  float pivot_y = gShapeType[0] == WEDGE ? uPivoty + (0.3333 - (NUM_PAD_PIXELS * 0.25 / out_point_size)) : uPivoty;
  vec2 pivot = vec2((uPivotx * 2.0) * point_size.x, (pivot_y * 2.0) * point_size.y);

  vec2 scale = point_size / (out_point_size + NUM_PAD_PIXELS);

  vec2 out_symbol_verts[MAX_SYMBOL_VERTS];
  int out_segment_count;
  int out_symbol_flags;
  getShapeData(gShapeType[0],
               scale,
               out_point_size,
               point_size,
               out_symbol_verts,
               out_segment_count,
               out_symbol_flags);

#if doAccumIndex == 1
#define EMIT_ACCUM_INDEX accumIdx = gAccumIdx[0]
#else
#define EMIT_ACCUM_INDEX
#endif
#define EMIT_UNIFORM_OUTPUTS                    \
  fId = gId[0];                                 \
  EMIT_ACCUM_INDEX;                             \
  fSegmentCount = out_segment_count;            \
  fSymbolFlags = out_symbol_flags;              \
  fPointSize = out_point_size;                  \
  fFillColor = gFillColor[0];                   \
  fStrokeColor = gStrokeColor[0];               \
  fStrokeWidth = out_stroke_width;              \
  fApproxMaxCoverage = out_approx_max_coverage; \
  fSymbolVerts[0] = out_symbol_verts[0];        \
  fSymbolVerts[1] = out_symbol_verts[1];        \
  fSymbolVerts[2] = out_symbol_verts[2];        \
  fSymbolVerts[3] = out_symbol_verts[3];        \
  fSymbolVerts[4] = out_symbol_verts[4];

  // VERTEX 0
  fUV = vec2(0.0, 0.0);
  gl_Position = vec4((vec2(-out_point_size, -out_point_size) + pivot) * rot_tm + pos, 0.0, 1.0);
  EMIT_UNIFORM_OUTPUTS;
  EmitVertex();

  // VERTEX 1
  fUV = vec2(1.0, 0.0);
  gl_Position = vec4((vec2(out_point_size, -out_point_size) + pivot) * rot_tm + pos, 0.0, 1.0);
  EMIT_UNIFORM_OUTPUTS;
  EmitVertex();

  // VERTEX 2
  fUV = vec2(0.0, 1.0);
  gl_Position = vec4((vec2(-out_point_size, out_point_size) + pivot) * rot_tm + pos, 0.0, 1.0);
  EMIT_UNIFORM_OUTPUTS;
  EmitVertex();

  // VERTEX 3
  fUV = vec2(1.0, 1.0);
  gl_Position = vec4((vec2(out_point_size, out_point_size) + pivot) * rot_tm + pos, 0.0, 1.0);
  EMIT_UNIFORM_OUTPUTS;
  EmitVertex();
}

void main() {
  // check for garbage vertex sentinel
  if (gShapeType[0] < NUM_SYMBOL_TYPES) {
    processVertex();
  }
  EndPrimitive();
}
