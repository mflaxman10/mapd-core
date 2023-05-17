// GEOMETRY SHADER

// Alternative version of lineTemplate.geom for 1D cross-section terrain renders
// Drop-in replacement but ignores most line attributes and renders a solid quad
// for each line segment, with the bottom at the bottom of the image

#extension GL_ARB_shader_draw_parameters : require

layout(lines_adjacency) in;
layout(triangle_strip, max_vertices = 4) out;

struct Viewport
{
  int x;
  int y;
  int width;
  int height;
};

layout(std430, binding = 0) uniform SHARED_VIEWPORT_UBO {
  Viewport viewport;
};

#define usePerVertId <usePerVertId>

#define usePerVertColor <usePerVertColor>
#define usePerVertOpacity <usePerVertOpacity>
#define usePerVertStrokeOpacity <usePerVertStrokeOpacity>

#define doStrokeAccum <doStrokeAccum>

#define NO_DIST_COORDS vec2(0.0)

// start input data
layout(location = 0) in uint64_t gRowId[];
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
layout(location = 0) flat out uint64_t fRowId;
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
  in float stroke_opacity,
  in bool is_bottom_vertex) {
  vec2 ndc_pos = ScreentoNDC(pos);
  if (is_bottom_vertex) {
    ndc_pos.y = -1.0;
  }
  gl_Position = vec4(ndc_pos, zw);
  fRowId = id;
#if doStrokeAccum == 1
  accumIdx = gAccumIdx[1];
#endif
  fNormDistCoords = norm_dist_coords;
  fColor = color;
  fOpacity = opacity;
  fStrokeOpacity = stroke_opacity;
  EmitVertex();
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

    // draw quad
    emitVertex(pos1, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1, false);
    emitVertex(pos2, zw2, id2, NO_DIST_COORDS, color2, opacity2, stroke_opacity2, false);
    emitVertex(pos1, zw1, id1, NO_DIST_COORDS, color1, opacity1, stroke_opacity1, true);
    emitVertex(pos2, zw2, id2, NO_DIST_COORDS, color2, opacity2, stroke_opacity2, true);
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
      gRowId[1],
#if usePerVertId == 1
      gRowId[2],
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
