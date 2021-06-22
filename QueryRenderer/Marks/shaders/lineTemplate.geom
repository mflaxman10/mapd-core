// GEOMETRY SHADER

#extension GL_ARB_shader_draw_parameters : require

layout(lines_adjacency) in;
layout(triangle_strip, max_vertices = 8) out;

struct Viewport
{
  int x;
  int y;
  int width;
  int height;
};

layout(<uniformBufferMemoryLayout>, binding = 0) uniform SHARED_VIEWPORT_UBO {
  Viewport viewport;
};

#define usePerVertId <usePerVertId>

#define usePerVertColor <usePerVertColor>
#define usePerVertOpacity <usePerVertOpacity>
#define usePerVertStrokeOpacity <usePerVertStrokeOpacity>

#define doStrokeAccum <doStrokeAccum>

#define LINE_JOIN_BEVEL 0
#define LINE_JOIN_ROUND 1
#define LINE_JOIN_MITER 2

#define NO_DIST_COORDS vec2(0.0)

// start input data
layout(location = 0) in uint64_t gId[];
#if doStrokeAccum == 1
layout(location = 1) in int gAccumIdx[];
#endif
layout(location = 2) in float gOpacity[];
layout(location = 3) in vec4 gColor[];
layout(location = 4) in float gStrokeWidth[];
layout(location = 5) in float gStrokeOpacity[];
layout(location = 6) in int gLineJoin[];
layout(location = 7) in float gMiterLimit[];
// end input data

// start output data
layout(location = 0) flat out uint64_t fPrimitiveId;
#if doStrokeAccum == 1
layout(location = 1) flat out int accumIdx;
#endif
layout(location = 2) out vec2 fNormDistCoords;
#if usePerVertColor == 1
layout(location = 3) out vec4 fColor;
#else
layout(location = 3) flat out vec4 fColor;
#endif
#if usePerVertOpacity == 1
layout(location = 4) out float fOpacity;
#else
layout(location = 4) flat out float fOpacity;
#endif
#if usePerVertStrokeOpacity == 1
layout(location = 5) out float fStrokeOpacity;
#else
layout(location = 5) flat out float fStrokeOpacity;
#endif
// end output data

vec2 ScreentoNDC(in vec2 v) {
  float nx = ((2.0 / float(viewport.width)) * (v.x - viewport.x)) - 1.0;
  float ny = ((2.0 / float(viewport.height)) * (v.y - viewport.y)) - 1.0;
  return vec2(nx, ny);
}

void emitVertex(
  in vec2 pos,
  in vec2 zw,
  in uint64_t id,
  in vec2 norm_dist_coords,
  in vec4 color,
  in float opacity,
  in float stroke_opacity) {
  gl_Position = vec4(ScreentoNDC(pos), zw);
  fPrimitiveId = id;
#if doStrokeAccum == 1
  accumIdx = gAccumIdx[1];
#endif
  fNormDistCoords = norm_dist_coords;
  fColor = color;
  fOpacity = opacity;
  fStrokeOpacity = stroke_opacity;
  EmitVertex();
}

vec2 orthogonal(in vec2 v) {
  return vec2(v.y, -v.x);
}

float cross(in vec2 v1, in vec2 v2) {
  return (v1.x * v2.y) - (v1.y * v2.x);
}

void renderStroke(
  in vec2 pos0,
  in vec2 pos1,
  in vec2 pos2,
  in vec2 zw1,
  in vec2 zw2,
  in uint64_t id1,
#if usePerVertId == 1
  in uint64_t id2,
#endif
  in vec4 color1,
#if usePerVertColor == 1
  in vec4 color2,
#endif
  in float opacity1,
#if usePerVertOpacity == 1
  in float opacity2,
#endif
  in float stroke_opacity1,
#if usePerVertStrokeOpacity == 1
  in float stroke_opacity2,
#endif
  in float begin_line_width,
  in float end_line_width,
  in int line_join,
  in float miter_limit) {
  // main segment
  vec2 segment_dir = pos2 - pos1;
  float segment_len = length(segment_dir);
  if (segment_len > 0.0) {
    // worth drawing this segment
    segment_dir = segment_dir / segment_len;

    // previous segment
    vec2 prev_segment_dir = pos1 - pos0;
    float prev_segment_dir_len = length(prev_segment_dir);
    if (prev_segment_dir_len > 0.0) {
      prev_segment_dir = prev_segment_dir / prev_segment_dir_len;
    } else {
      prev_segment_dir = segment_dir;
    }

    // main segment
    vec2 segment_norm = orthogonal(segment_dir);

    // line widths
    float begin_line_half_width = 0.5 * begin_line_width;
    float end_line_half_width = 0.5 * end_line_width;
    vec2 begin_line_half_width_offset = segment_norm * begin_line_half_width;
    vec2 end_line_half_width_offset = segment_norm * end_line_half_width;

    // the four corners of the main segment
    vec2 pos1a = pos1 + begin_line_half_width_offset;
    vec2 pos1b = pos1 - begin_line_half_width_offset;
    vec2 pos2a = pos2 + end_line_half_width_offset;
    vec2 pos2b = pos2 - end_line_half_width_offset;

    // if not doing per-vertex
#if usePerVertId == 0
    uint64_t id2 = id1;
#endif
#if usePerVertColor == 0
    vec4 color2 = color1;
#endif
#if usePerVertOpacity == 0
    float opacity2 = opacity1;
#endif
#if usePerVertStrokeOpacity == 0
    float stroke_opacity2 = stroke_opacity1;
#endif

    // draw the joint with the previous segment
    vec2 prev_segment_norm = orthogonal(prev_segment_dir);
    if (line_join == LINE_JOIN_BEVEL) {
      // single triangle to fill bevel
      if (cross(prev_segment_dir, segment_dir) > 0.0) {
        // right turn
        vec2 prev_pos2a = pos1 + (begin_line_half_width * prev_segment_norm);
        emitVertex(prev_pos2a, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
        emitVertex(pos1a, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
        emitVertex(pos1, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
        EndPrimitive();
      } else {
        // left turn
        vec2 prev_pos2b = pos1 - (begin_line_half_width * prev_segment_norm);
        emitVertex(prev_pos2b, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
        emitVertex(pos1, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
        emitVertex(pos1b, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
        EndPrimitive();
      }
    } else {
      // two triangles for miter or round
      vec2 half_norm_sum = prev_segment_norm + segment_norm;
      float half_norm_sum_length = length(half_norm_sum);
      // skip joint if segment doubles back on itself
      if (half_norm_sum_length > 0.0) {
        vec2 half_norm = half_norm_sum / half_norm_sum_length;
        float inv_miter_limit = 1.0 / clamp(miter_limit, 1.0, 10.0);
        float half_dot_limited = max(dot(half_norm, segment_norm), inv_miter_limit);
        vec2 miter_pos_norm = half_norm / half_dot_limited;
        if (cross(prev_segment_dir, segment_dir) > 0.0) {
          // right turn
          vec2 prev_pos2a_norm = prev_segment_norm;
          vec2 pos1a_norm = segment_norm;
          vec2 prev_pos2a = pos1 + (begin_line_half_width * prev_pos2a_norm);
          vec2 miter_pos = pos1 + (begin_line_half_width * miter_pos_norm);
          if (line_join == LINE_JOIN_ROUND) {
            // draw with coords for clipping
            emitVertex(prev_pos2a, zw1, id1, prev_pos2a_norm, color1, opacity1, stroke_opacity1);
            emitVertex(miter_pos, zw1, id1, miter_pos_norm, color1, opacity1, stroke_opacity1);
            emitVertex(pos1, zw1, id1, vec2(0.0), color1, opacity1, stroke_opacity1);
            emitVertex(pos1a, zw1, id1, pos1a_norm, color1, opacity1, stroke_opacity1);
            EndPrimitive();
          } else {
            // draw with no coords
            emitVertex(prev_pos2a, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
            emitVertex(miter_pos, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
            emitVertex(pos1, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
            emitVertex(pos1a, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
            EndPrimitive();
          }
        } else {
          // left turn
          vec2 prev_pos2b_norm = prev_segment_norm;
          vec2 pos1b_norm = segment_norm;
          vec2 prev_pos2b = pos1 - (begin_line_half_width * prev_pos2b_norm);
          vec2 miter_pos = pos1 - (begin_line_half_width * miter_pos_norm);
          if (line_join == LINE_JOIN_ROUND) {
            // draw with coords for clipping
            emitVertex(prev_pos2b, zw1, id1, prev_pos2b_norm, color1, opacity1, stroke_opacity1);
            emitVertex(pos1, zw1, id1, vec2(0.0), color1, opacity1, stroke_opacity1);
            emitVertex(miter_pos, zw1, id1, miter_pos_norm, color1, opacity1, stroke_opacity1);
            emitVertex(pos1b, zw1, id1, pos1b_norm, color1, opacity1, stroke_opacity1);
            EndPrimitive();
          } else {
            // draw with no coords
            emitVertex(prev_pos2b, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
            emitVertex(pos1, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
            emitVertex(miter_pos, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
            emitVertex(pos1b, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
            EndPrimitive();
          }
        }
      }
    }

    // draw the main segment
    emitVertex(pos1a, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
    emitVertex(pos2a, zw2, id2, NO_DIST_COORDS, color2, opacity2, stroke_opacity2);
    emitVertex(pos1b, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1);
    emitVertex(pos2b, zw2, id2, NO_DIST_COORDS, color2, opacity2, stroke_opacity2);
    EndPrimitive();
  }
}

void main() {
#if doStrokeAccum == 1
  // always draw
  {
#else
  // draw if not transparent
  if (gColor[1].a > 0.0 || gColor[2].a > 0.0) {
#endif
    renderStroke(
      gl_in[0].gl_Position.xy,
      gl_in[1].gl_Position.xy,
      gl_in[2].gl_Position.xy,
      gl_in[1].gl_Position.zw,
      gl_in[2].gl_Position.zw,
      gId[1],
#if usePerVertId == 1
      gId[2],
#endif
      gColor[1],
#if usePerVertColor == 1
      gColor[2],
#endif
      gOpacity[1],
#if usePerVertOpacity == 1
      gOpacity[2],
#endif
      gStrokeOpacity[1],
#if usePerVertStrokeOpacity == 1
      gStrokeOpacity[2],
#endif
      gStrokeWidth[1],
      gStrokeWidth[2],
      gLineJoin[1],
      gMiterLimit[1]);
  }
}
