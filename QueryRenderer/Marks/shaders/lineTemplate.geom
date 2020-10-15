// GEOMETRY SHADER

#extension GL_ARB_shader_draw_parameters : require

layout(lines_adjacency) in;
layout(triangle_strip, max_vertices = 10) out;

struct Viewport
{
  int x;
  int y;
  int width;
  int height;
};

layout(std140) uniform LINE_GEOM_UBO_TYPE {
  Viewport viewport_geom;
};

#define usePerVertId <usePerVertId>
#define numid <numid>

#define usePerVertColor <usePerVertColor>
#define usePerVertOpacity <usePerVertOpacity>
#define usePerVertStrokeOpacity <usePerVertStrokeOpacity>

#define doStrokeAccum <doStrokeAccum>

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
layout(location = 0) flat out uint64_t fPrimitiveId;  // the id of the primitive
#if doStrokeAccum == 1
layout(location = 1) flat out int accumIdx;
#endif
layout(location = 2) flat out int fLineJoin;
layout(location = 3) out vec2 fNormDistCoords;
layout(location = 4) flat out int fIsCorner;
#if usePerVertColor == 1
layout(location = 5) out vec4 fColor;
#else
layout(location = 5) flat out vec4 fColor;
#endif
#if usePerVertOpacity == 1
layout(location = 6) out float fOpacity;
#else
layout(location = 6) flat out float fOpacity;
#endif
#if usePerVertStrokeOpacity == 1
layout(location = 7) out float fStrokeOpacity;
#else
layout(location = 7) flat out float fStrokeOpacity;
#endif
// end output data

vec2 ScreentoNDC(in vec2 v) {
  return vec2(((2.0 / float(viewport_geom.width)) * (v.x - viewport_geom.x)) - 1, ((2.0 / float(viewport_geom.height)) * (v.y -
viewport_geom.y)) - 1);
}

void emitVertex(in vec2 pos,
                in vec2 zw,
                in uint64_t primitive_id,
                in vec2 norm_dist_coords,
                in int is_corner,
                in vec4 color,
                in float opacity,
                in float stroke_opacity) {
  gl_Position = vec4(ScreentoNDC(pos), zw);
  fPrimitiveId = primitive_id;
#if doStrokeAccum == 1
  accumIdx = gAccumIdx[1];
#endif
  fLineJoin = gLineJoin[1];
  fNormDistCoords = norm_dist_coords;
  fIsCorner = is_corner;
  fColor = color;
  fOpacity = opacity;
  fStrokeOpacity = stroke_opacity;
  EmitVertex();
}

void emitBevelVertexData(
      in vec2 pos1,
      in vec2 zw1,
      in vec2 miter1,
      in vec2 halfMiter1,
      in float halfMiterLength1,
      in float halfThickness1,
      in float fullThickness1,
      in uint64_t id1,
      in vec4 color1,
      in float opacity1,
      in float strokeOpacity1,
      in vec2 pos2,
      in vec2 zw2,
      in vec2 miter2,
      in vec2 halfMiter2,
      in float halfMiterLength2,
      in float halfThickness2,
      in float fullThickness2,
#if usePerVertId == 1
      in uint64_t id2,
#endif
#if usePerVertColor == 1
      in vec4 color2,
#endif
#if usePerVertOpacity == 1
      in float opacity2,
#endif
#if usePerVertStrokeOpacity == 1
      in float strokeOpacity2,
#endif
      in vec2 lineNorm,
      bool swap)
{
  float ratio;
  vec2 halfPrevLineNorm = halfThickness1 * lineNorm;
  vec2 halfNextLineNorm = halfThickness2 * lineNorm;

  vec2 miterPt1 = pos1 + halfMiter1;
  vec2 miterPt2 = pos2 + halfMiter2;
  vec2 cornerPt1a = pos1 + halfPrevLineNorm;
  vec2 cornerPt1b = pos1 - halfPrevLineNorm;
  vec2 cornerPt2a = pos2 + halfNextLineNorm;
  vec2 cornerPt2b = pos2 - halfNextLineNorm;

  vec2 norm_dist_coords = vec2(0.0, 0.0);
  
  uint64_t primitive_id = id1;
  vec4 color = color1;
  float opacity = opacity1;
  float stroke_opacity = strokeOpacity1;
  int is_corner = 1;
  norm_dist_coords[0] = halfMiterLength1 / dot(halfPrevLineNorm, miter1);
  emitVertex(miterPt1, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  norm_dist_coords[0] = 1.0;
  emitVertex(cornerPt1a, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  // will be 0 the rest of the way out
  norm_dist_coords[0] = 0.0;
  emitVertex(pos1, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  EndPrimitive();

  // will not be a vertex of a corner triangle until we write out
  // the last tri
  is_corner = 0;
  emitVertex(cornerPt1a, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  emitVertex(cornerPt1b, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  emitVertex(cornerPt2a, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  emitVertex(cornerPt2b, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  EndPrimitive();

#if usePerVertId == 1
  primitive_id = id2;
#endif

#if usePerVertColor == 1
  color = color2;
#endif

#if usePerVertOpacity == 1
  opacity = opacity2;
#endif

#if usePerVertStrokeOpacity == 1
  stroke_opacity = strokeOpacity2;
#endif

  is_corner = 1;
  emitVertex(pos2, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  if (swap) {
    norm_dist_coords[0] = 1.0;
    emitVertex(cornerPt2b, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

    norm_dist_coords[0] = halfMiterLength2 / -dot(halfNextLineNorm, miter2);
    emitVertex(miterPt2, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  } else {
    norm_dist_coords[0] = 1.0;
    emitVertex(cornerPt2a, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

    norm_dist_coords[0] = halfMiterLength2 / dot(halfNextLineNorm, miter2);
    emitVertex(miterPt2, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  }

  EndPrimitive();
}

void emitRoundVertexData(
      in vec2 pos1,
      in vec2 zw1,
      in vec2 miter1,
      in vec2 halfMiter1,
      in float halfMiterLength1,
      in float halfThickness1,
      in float fullThickness1,
      in uint64_t id1,
      in vec4 color1,
      in float opacity1,
      in float strokeOpacity1,
      in vec2 pos2,
      in vec2 zw2,
      in vec2 miter2,
      in vec2 halfMiter2,
      in float halfMiterLength2,
      in float halfThickness2,
      in float fullThickness2,
#if usePerVertId == 1
      in uint64_t id2,
#endif
#if usePerVertColor == 1
      in vec4 color2,
#endif
#if usePerVertOpacity == 1
      in float opacity2,
#endif
#if usePerVertStrokeOpacity == 1
      in float strokeOpacity2,
#endif
      in vec2 lineNorm,
      bool swap)
{

  float ratio;
  vec2 halfPrevLineNorm = halfThickness1 * lineNorm;
  vec2 halfNextLineNorm = halfThickness2 * lineNorm;

  vec2 miterPt1 = pos1 + halfMiter1;
  vec2 cornerPt1a = pos1 + halfPrevLineNorm;
  vec2 cornerPt1b = pos1 - halfPrevLineNorm;

  vec2 miterPt2 = pos2 + halfMiter2;
  vec2 cornerPt2a = pos2 + halfNextLineNorm;
  vec2 cornerPt2b = pos2 - halfNextLineNorm;

  vec2 norm_dist_coords = vec2(0.0, 0.0);

  uint64_t primitive_id = id1;
  vec4 color = color1;
  float opacity = opacity1;
  float stroke_opacity = strokeOpacity1;
  int is_corner = 1;
  norm_dist_coords = halfMiter1 / halfThickness1;
  emitVertex(miterPt1, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  norm_dist_coords = lineNorm;
  emitVertex(cornerPt1a, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  // will be 0 the rest of the way out
  norm_dist_coords = vec2(0, 0);
  emitVertex(pos1, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  EndPrimitive();

  // will not be a vertex of a corner triangle until we write out
  // the last tri
  is_corner = 0;
  emitVertex(cornerPt1a, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  emitVertex(cornerPt1b, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  emitVertex(cornerPt2a, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  emitVertex(cornerPt2b, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  EndPrimitive();

#if usePerVertId == 1
  primitive_id = id2;
#endif

#if usePerVertColor == 1
  color = color2;
#endif

#if usePerVertOpacity == 1
  opacity = opacity2;
#endif

#if usePerVertStrokeOpacity == 1
  stroke_opacity = strokeOpacity2;
#endif

  is_corner = 1;
  emitVertex(pos2, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  if (swap) {
    norm_dist_coords = -1 * lineNorm;
    emitVertex(cornerPt2b, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

    norm_dist_coords = halfMiter2 / halfThickness2;
    emitVertex(miterPt2, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  } else {
    norm_dist_coords = lineNorm;
    emitVertex(cornerPt2a, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

    norm_dist_coords = halfMiter2 / halfThickness2;
    emitVertex(miterPt2, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  }

  EndPrimitive();
}

void emitMiterVertexData(
      in vec2 pos1,
      in vec2 zw1,
      in float miterLimit,
      in vec2 miter1,
      in vec2 halfMiter1,
      in float halfMiterLength1,
      in float halfThickness1,
      in float fullThickness1,
      in uint64_t id1,
      in vec4 color1,
      in float opacity1,
      in float strokeOpacity1,
      in vec2 pos2,
      in vec2 zw2,
      in vec2 miter2,
      in vec2 halfMiter2,
      in float halfMiterLength2,
      in float halfThickness2,
      in float fullThickness2,
#if usePerVertId == 1
      in uint64_t id2,
#endif
#if usePerVertColor == 1
      in vec4 color2,
#endif
#if usePerVertOpacity == 1
      in float opacity2,
#endif
#if usePerVertStrokeOpacity == 1
      in float strokeOpacity2,
#endif
      in vec2 lineNorm,
      bool swap)
{
  float ratio;
  vec2 halfPrevLineNorm = halfThickness1 * lineNorm;
  vec2 halfNextLineNorm = halfThickness2 * lineNorm;

  vec2 miterPt1 = pos1 + halfMiter1;
  vec2 cornerPt1a = pos1 + halfPrevLineNorm;
  vec2 cornerPt1b = pos1 - halfPrevLineNorm;

  vec2 miterPt2 = pos2 + halfMiter2;
  vec2 cornerPt2a = pos2 + halfNextLineNorm;
  vec2 cornerPt2b = pos2 - halfNextLineNorm;

  vec2 norm_dist_coords = vec2(0.0, 0.0);

  uint64_t primitive_id = id1;
  vec4 color = color1;
  float opacity = opacity1;
  float stroke_opacity = strokeOpacity1;
  int is_corner = 1;
  if (miterLimit > 0 && halfMiterLength1 / halfThickness1 > miterLimit) {
    norm_dist_coords[0] = halfMiterLength1 / dot(halfPrevLineNorm, miter1);
  } else {
    norm_dist_coords[0] = 1.0;
  }

  emitVertex(miterPt1, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  norm_dist_coords[0] = 1.0;
  emitVertex(cornerPt1a, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  // will be 0 the rest of the way out
  norm_dist_coords[0] = 0.0;
  emitVertex(pos1, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  EndPrimitive();

  // will not be a vertex of a corner triangle until we write out
  // the last tri
  is_corner = 0;
  emitVertex(cornerPt1a, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  emitVertex(cornerPt1b, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  emitVertex(cornerPt2a, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  emitVertex(cornerPt2b, zw1, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  EndPrimitive();


#if usePerVertId == 1
  primitive_id = id2;
#endif

#if usePerVertColor == 1
  color = color2;
#endif

#if usePerVertOpacity == 1
  opacity == opacity2;
#endif

#if usePerVertStrokeOpacity == 1
  stroke_opacity == strokeOpacity2;
#endif

  is_corner = 1;
  emitVertex(pos2, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

  if (swap) {
    norm_dist_coords[0] = 1.0;
    emitVertex(cornerPt2b, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

    if (miterLimit > 0 && halfMiterLength2 / halfThickness2 > miterLimit) {
      norm_dist_coords[0] = halfMiterLength2 / -dot(halfNextLineNorm, miter2);
    }
    emitVertex(miterPt2, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  } else {
    norm_dist_coords[0] = 1.0;
    emitVertex(cornerPt2a, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);

    if (miterLimit > 0 && halfMiterLength2 / halfThickness2 > miterLimit) {
      norm_dist_coords[0] = halfMiterLength2 / dot(halfNextLineNorm, miter2);
    }
    emitVertex(miterPt2, zw2, primitive_id, norm_dist_coords, is_corner, color, opacity, stroke_opacity);
  }

  EndPrimitive();
}

void renderStroke(
  in vec2 pos0, in vec2 pos1, in vec2 pos2, in vec2 pos3,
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
  in float strokeOpacity1,
#if usePerVertStrokeOpacity == 1
  in float strokeOpacity2,
#endif
  in vec2 zw1, in vec2 zw2,
  in float strokeWidth1, in float strokeWidth2,
  in float miterLimit
) {
  vec2 lineDir = pos2 - pos1;
  if (length(lineDir) > 0) {
    float prevThickness = strokeWidth1;
    float nextThickness = strokeWidth2;

    float prevHalfThickness = 0.5 * prevThickness;
    float nextHalfThickness = 0.5 * nextThickness;
    float prevMiterDot, nextMiterDot;

    lineDir = normalize(lineDir);

    vec2 prevTangent = pos1 - pos0;
    if (length(prevTangent) > 0) {
      prevTangent = normalize(prevTangent);
      if (length(lineDir + prevTangent) > 0) {
        prevTangent = normalize(lineDir + prevTangent);
      }
      prevMiterDot = dot(prevTangent, lineDir);
      if (abs(prevMiterDot) < 0.01) {
        prevTangent = lineDir;
        prevMiterDot = 1.0;
      }
    } else {
      prevTangent = lineDir;
      prevMiterDot = 1.0;
    }

    vec2 prevMiter = vec2(prevTangent.y, -prevTangent.x);
    vec2 prevLineNorm = vec2(lineDir.y, -lineDir.x);
    float prevDot = dot(lineDir, prevMiter);
    if (prevDot > 0) {
      prevMiter *= -1;
      prevLineNorm *= -1;
    }
    float prevMiterHalfLength = prevHalfThickness / prevMiterDot;
    vec2 prevMiterHalf = prevMiterHalfLength * prevMiter;

    vec2 nextTangent = pos3 - pos2;
    if (length(nextTangent) > 0) {
      nextTangent = normalize(nextTangent);
      if (length(nextTangent + lineDir) > 0) {
        nextTangent = normalize(nextTangent + lineDir);
      }
      nextMiterDot = dot(lineDir, nextTangent);
      if (abs(nextMiterDot) < 0.01) {
        nextTangent = lineDir;
        nextMiterDot = 1.0;
      }
    } else {
      nextTangent = lineDir;
      nextMiterDot = 1.0;
    }

    vec2 nextMiter = vec2(nextTangent.y, -nextTangent.x);
    vec2 nextLineNorm = vec2(lineDir.y, -lineDir.x);
    float nextDot = dot(lineDir, nextMiter);
    if (nextDot < 0) {
      nextMiter *= -1;
      nextLineNorm *= -1;
    }
    float nextMiterHalfLength = nextHalfThickness / nextMiterDot;
    vec2 nextMiterHalf = nextMiterHalfLength * nextMiter;

    bool swap = (dot(prevLineNorm, nextLineNorm) < 0);

    if (gLineJoin[1] == 0) {
      emitBevelVertexData(
        pos1, zw1,
        prevMiter, prevMiterHalf, prevMiterHalfLength,
        prevHalfThickness, prevThickness,
        id1,
        color1,
        opacity1,
        strokeOpacity1,
        pos2, zw2,
        nextMiter, nextMiterHalf, nextMiterHalfLength,
        nextHalfThickness, nextThickness,
#if usePerVertId == 1
        id2,
#endif
#if usePerVertColor == 1
        color2,
#endif
#if usePerVertOpacity == 1
        opacity2,
#endif
#if usePerVertStrokeOpacity == 1
        strokeOpacity2,
#endif
        prevLineNorm, swap);
    } else if (gLineJoin[1] == 1) {
      emitRoundVertexData(
        pos1, zw1,
        prevMiter, prevMiterHalf, prevMiterHalfLength,
        prevHalfThickness, prevThickness,
        id1,
        color1,
        opacity1,
        strokeOpacity1,
        pos2, zw2,
        nextMiter, nextMiterHalf, nextMiterHalfLength,
        nextHalfThickness, nextThickness,
#if usePerVertId == 1
        id2,
#endif
#if usePerVertColor == 1
        color2,
#endif
#if usePerVertOpacity == 1
        opacity2,
#endif
#if usePerVertStrokeOpacity == 1
        strokeOpacity2,
#endif
        prevLineNorm, swap);
    } else {
      emitMiterVertexData(
        pos1, zw1,
        miterLimit, prevMiter, prevMiterHalf, prevMiterHalfLength,
        prevHalfThickness, prevThickness,
        id1,
        color1,
        opacity1,
        strokeOpacity1,
        pos2, zw2,
        nextMiter, nextMiterHalf, nextMiterHalfLength,
        nextHalfThickness, nextThickness,
#if usePerVertId == 1
        id2,
#endif
#if usePerVertColor == 1
        color2,
#endif
#if usePerVertOpacity == 1
        opacity2,
#endif
#if usePerVertStrokeOpacity == 1
        strokeOpacity2,
#endif
        prevLineNorm, swap);
    }
  }
}

void main() {
#if doStrokeAccum == 1
  if (true) { // force geometry build for all lines when doing accumulation rendering
#else
  if (gColor[1].a > 0.0) {
#endif
    vec2 pos0 = gl_in[0].gl_Position.xy;
    vec2 pos1 = gl_in[1].gl_Position.xy;
    vec2 pos2 = gl_in[2].gl_Position.xy;
    vec2 pos3 = gl_in[3].gl_Position.xy;

    renderStroke(
      pos0, pos1, pos2, pos3,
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
      gl_in[1].gl_Position.zw, gl_in[2].gl_Position.zw,
      gStrokeWidth[1], gStrokeWidth[2],
      gMiterLimit[1]);
  }
}
