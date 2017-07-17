#ifndef SYMBOLDYNAMICTEMPLATE_GEOM_H_
#define SYMBOLDYNAMICTEMPLATE_GEOM_H_

#include <string>

namespace QueryRenderer {
struct SymbolDynamicTemplate_Geom {
  static const std::string source;
};

const std::string SymbolDynamicTemplate_Geom::source =
    R"glsl(
// GEOMETRY SHADER

#version 450 core

#define isFillPass <isFillPass>
layout(points) in;
#if isFillPass == 1
layout(triangle_strip, max_vertices = 12) out;
#else
layout(triangle_strip, max_vertices = 100) out;
#endif

uniform float uPivotx;
uniform float uPivoty;

#if EXT_GL_NV_gpu_shader5 == 1 || EXT_GL_AMD_gpu_shader_int64 == 1
#define EXP_TYPE uint64_t
#else
#define EXP_TYPE uint
#endif

#define inTid <inTidType>
#define inTidEnum <inTidEnum>
// start input data
in mat3x2 gmvp[];
in inTid gPrimitiveId[];
in vec4 gColor[];        // the output color of the primitive
in uint gShapeType[];
in float gWidth[];
in float gHeight[];
#if isFillPass == 0
in float gStrokeWidth[];
in int gLineJoin[];
in float gMiterLimit[];
#endif // isFillPass == 0
// end input data

// start output data
flat out inTid fPrimitiveId;  // the id of the primitive
flat out vec4 fColor;        // the output color of the primitive
flat out uint fShapeType; // the shape type enum val
flat out float fPointSize;
out vec2 fouterUVCoord;
#if isFillPass == 0
flat out int fLineJoin;
out vec2 fNormDistCoords;
flat out int fIsCorner;
out vec2 finnerUVCoord;
flat out float fStrokeWidth;
#endif // isFillPass == 0
// end output data

struct Vertex
{
  vec4 pos;
  vec2 uv;
};

vec4 transformVertex(in mat3x2 mvp, in vec2 pos, in vec2 zw) {
  return vec4((pos.x + uPivotx) * mvp[0][0] + mvp[2][0], (pos.y + uPivoty) * mvp[1][1] + mvp[2][1], zw);
}
void setVertex(out Vertex v, in vec2 pos, in vec2 zw, in vec2 uv) {
  v.pos = transformVertex(gmvp[0], pos, zw);
  v.uv = uv;
}

#if isFillPass == 0
// viewport data
struct Viewport
{
  int x;
  int y;
  int width;
  int height;
};
uniform Viewport viewport;

vec2 NDCtoScreen(in vec2 pos) {
  return vec2((pos.x + 1) * (float(viewport.width) / 2.0) + viewport.x, (pos.y + 1) * (float(viewport.height) /
2.0) +
viewport.y);
}

void emitShapeInfo() {
  fLineJoin = gLineJoin[0];
  fStrokeWidth = gStrokeWidth[0];
}
#define usePerVertId 0
#define usePerVertColor 0
vec2 ScreentoNDC(in vec2 v) {
  return vec2(((2.0 / float(viewport.width)) * (v.x - viewport.x)) - 1, ((2.0 / float(viewport.height)) * (v.y -
viewport.y)) - 1);
}
void emitVertex(in vec2 pos, in vec2 zw) {
  gl_Position = vec4(ScreentoNDC(pos), zw);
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
      in inTid id1,
      in vec4 color1,
      in vec2 pos2,
      in vec2 zw2,
      in vec2 miter2,
      in vec2 halfMiter2,
      in float halfMiterLength2,
      in float halfThickness2,
      in float fullThickness2,
#if usePerVertId == 1
      in inTid id2,
#endif
#if usePerVertColor == 1
      in vec4 color2,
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

  fNormDistCoords = vec2(0, 0);

  fPrimitiveId = id1;
  fColor = color1;
  fIsCorner = 1;
  fNormDistCoords[0] = halfMiterLength1 / dot(halfPrevLineNorm, miter1);
  emitVertex(miterPt1, zw1);

  fNormDistCoords[0] = 1.0;
  emitVertex(cornerPt1a, zw1);

  // will be 0 the rest of the way out
  fNormDistCoords[0] = 0.0;
  emitVertex(pos1, zw1);

  EndPrimitive();

  // will not be a vertex of a corner triangle until we write out
  // the last tri
  fIsCorner = 0;
  emitVertex(cornerPt1a, zw1);
  emitVertex(cornerPt1b, zw1);
  emitVertex(cornerPt2a, zw1);
  emitVertex(cornerPt2b, zw1);
  EndPrimitive();

#if usePerVertId == 1
  fPrimitiveId = id2;
#endif

#if usePerVertColor == 1
  fColor = color2;
#endif

  fIsCorner = 1;
  emitVertex(pos2, zw2);

  if (swap) {
    fNormDistCoords[0] = 1.0;
    emitVertex(cornerPt2b, zw2);

    fNormDistCoords[0] = halfMiterLength2 / -dot(halfNextLineNorm, miter2);
    emitVertex(miterPt2, zw2);
  } else {
    fNormDistCoords[0] = 1.0;
    emitVertex(cornerPt2a, zw2);

    fNormDistCoords[0] = halfMiterLength2 / dot(halfNextLineNorm, miter2);
    emitVertex(miterPt2, zw2);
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
      in inTid id1,
      in vec4 color1,
      in vec2 pos2,
      in vec2 zw2,
      in vec2 miter2,
      in vec2 halfMiter2,
      in float halfMiterLength2,
      in float halfThickness2,
      in float fullThickness2,
#if usePerVertId == 1
      in inTid id2,
#endif
#if usePerVertColor == 1
      in vec4 color2,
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

  fNormDistCoords = vec2(0, 0);

  fPrimitiveId = id1;
  fColor = color1;
  fIsCorner = 1;
  fNormDistCoords = halfMiter1 / halfThickness1;
  emitVertex(miterPt1, zw1);

  fNormDistCoords = lineNorm;
  emitVertex(cornerPt1a, zw1);

  // will be 0 the rest of the way out
  fNormDistCoords = vec2(0, 0);
  emitVertex(pos1, zw1);

  EndPrimitive();

  // will not be a vertex of a corner triangle until we write out
  // the last tri
  fIsCorner = 0;
  emitVertex(cornerPt1a, zw1);
  emitVertex(cornerPt1b, zw1);
  emitVertex(cornerPt2a, zw1);
  emitVertex(cornerPt2b, zw1);

  EndPrimitive();

#if usePerVertId == 1
  fPrimitiveId = id2;
#endif

#if usePerVertColor == 1
  fColor = color2;
#endif

  fIsCorner = 1;
  emitVertex(pos2, zw2);

  if (swap) {
    fNormDistCoords = -1 * lineNorm;
    emitVertex(cornerPt2b, zw2);

    fNormDistCoords = halfMiter2 / halfThickness2;
    emitVertex(miterPt2, zw2);
  } else {
    fNormDistCoords = lineNorm;
    emitVertex(cornerPt2a, zw2);

    fNormDistCoords = halfMiter2 / halfThickness2;
    emitVertex(miterPt2, zw2);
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
      in inTid id1,
      in vec4 color1,
      in vec2 pos2,
      in vec2 zw2,
      in vec2 miter2,
      in vec2 halfMiter2,
      in float halfMiterLength2,
      in float halfThickness2,
      in float fullThickness2,
#if usePerVertId == 1
      in inTid id2,
#endif
#if usePerVertColor == 1
      in vec4 color2,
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

  fNormDistCoords = vec2(0, 0);

  fPrimitiveId = id1;
  fColor = color1;
  fIsCorner = 1;
  if (miterLimit > 0 && halfMiterLength1 / halfThickness1 > miterLimit) {
    fNormDistCoords[0] = halfMiterLength1 / dot(halfPrevLineNorm, miter1);
  } else {
    fNormDistCoords[0] = 1.0;
  }

  emitVertex(miterPt1, zw1);

  fNormDistCoords[0] = 1.0;
  emitVertex(cornerPt1a, zw1);

  // will be 0 the rest of the way out
  fNormDistCoords[0] = 0.0;
  emitVertex(pos1, zw1);

  EndPrimitive();

  // will not be a vertex of a corner triangle until we write out
  // the last tri
  fIsCorner = 0;
  emitVertex(cornerPt1a, zw1);
  emitVertex(cornerPt1b, zw1);
  emitVertex(cornerPt2a, zw1);
  emitVertex(cornerPt2b, zw1);

  EndPrimitive();


#if usePerVertId == 1
  fPrimitiveId = id2;
#endif

#if usePerVertColor == 1
  fColor = color2;
#endif

  fIsCorner = 1;
  emitVertex(pos2, zw2);

  if (swap) {
    fNormDistCoords[0] = 1.0;
    emitVertex(cornerPt2b, zw2);

    if (miterLimit > 0 && halfMiterLength2 / halfThickness2 > miterLimit) {
      fNormDistCoords[0] = halfMiterLength2 / -dot(halfNextLineNorm, miter2);
    }
    emitVertex(miterPt2, zw2);
  } else {
    fNormDistCoords[0] = 1.0;
    emitVertex(cornerPt2a, zw2);

    if (miterLimit > 0 && halfMiterLength2 / halfThickness2 > miterLimit) {
      fNormDistCoords[0] = halfMiterLength2 / dot(halfNextLineNorm, miter2);
    }
    emitVertex(miterPt2, zw2);
  }

  EndPrimitive();
}
void renderStroke(
  in vec2 pos0, in vec2 pos1, in vec2 pos2, in vec2 pos3,
  in inTid id1,
#if usePerVertId == 1
  in inTid id2,
#endif
  in vec4 color1,
#if usePerVertColor == 1
  in vec4 color2,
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

    emitShapeInfo();
    if (fLineJoin == 0) {
      emitBevelVertexData(
        pos1, zw1,
        prevMiter, prevMiterHalf, prevMiterHalfLength,
        prevHalfThickness, prevThickness,
        id1,
        color1,
        pos2, zw2,
        nextMiter, nextMiterHalf, nextMiterHalfLength,
        nextHalfThickness, nextThickness,
#if usePerVertId == 1
        id2,
#endif
#if usePerVertColor == 1
        color2,
#endif
        prevLineNorm, swap);
    } else if (fLineJoin == 1) {
      emitRoundVertexData(
        pos1, zw1,
        prevMiter, prevMiterHalf, prevMiterHalfLength,
        prevHalfThickness, prevThickness,
        id1,
        color1,
        pos2, zw2,
        nextMiter, nextMiterHalf, nextMiterHalfLength,
        nextHalfThickness, nextThickness,
#if usePerVertId == 1
        id2,
#endif
#if usePerVertColor == 1
        color2,
#endif
        prevLineNorm, swap);
    } else {
      emitMiterVertexData(
        pos1, zw1,
        miterLimit, prevMiter, prevMiterHalf, prevMiterHalfLength,
        prevHalfThickness, prevThickness,
        id1,
        color1,
        pos2, zw2,
        nextMiter, nextMiterHalf, nextMiterHalfLength,
        nextHalfThickness, nextThickness,
#if usePerVertId == 1
        id2,
#endif
#if usePerVertColor == 1
        color2,
#endif
        prevLineNorm, swap);
    }
  }
}

void renderPolyStroke(in Vertex v0, in Vertex v1, in Vertex v2, in Vertex v3) {
  vec2 pos0 = NDCtoScreen(v0.pos.xy);
  vec2 pos1 = NDCtoScreen(v1.pos.xy);
  vec2 pos2 = NDCtoScreen(v2.pos.xy);
  vec2 pos3 = NDCtoScreen(v3.pos.xy);

  renderStroke(
    pos0, pos1, pos2, pos3,
    gPrimitiveId[0],
    gColor[0],
    v1.pos.zw, v2.pos.zw,
    gStrokeWidth[0], gStrokeWidth[0], gMiterLimit[0]);
}
#endif // isFillPass == 0
void emitVertexStruct(in Vertex vert) {
  fouterUVCoord = vert.uv;
  gl_Position = vert.pos;
  EmitVertex();
}

void setAndEmitVertex(out Vertex v, in vec2 pos, in vec2 zw, in vec2 uv) {
  setVertex(v, pos, zw, uv);
  emitVertexStruct(v);
}

#if isFillPass == 0
void emitCircleStrokeVertex(in Vertex v) {
  fLineJoin = gLineJoin[0];
  fNormDistCoords = vec2(0);
  fIsCorner = 0;
  fStrokeWidth = gStrokeWidth[0];

  float strokewRatio = fStrokeWidth / gWidth[0];
  float strokewDenom = 1.0 - 2*strokewRatio;
  float strokehRatio = fStrokeWidth / gHeight[0];
  float strokehDenom = 1.0 - 2*strokehRatio;
  if (strokewDenom <= 0 || strokehDenom <= 0) {
    finnerUVCoord = vec2(0.0);
  } else {
    finnerUVCoord.x = (v.uv.x - strokewRatio) / strokewDenom;
    finnerUVCoord.y = (v.uv.y - strokehRatio) / strokehDenom;
  }
  emitVertexStruct(v);
}
#endif

void emitCircle() {
  Vertex v;
  vec2 zw = gl_in[0].gl_Position.zw;
#if isFillPass == 1
  fPointSize = sqrt(gWidth[0] * gHeight[0]);
  setAndEmitVertex(v, vec2(-0.5, -0.5), zw, vec2(0.0, 0.0));
  setAndEmitVertex(v, vec2(-0.5, 0.5), zw, vec2(0.0, 1.0));
  setAndEmitVertex(v, vec2(0.5, -0.5), zw, vec2(1.0, 0.0));
  setAndEmitVertex(v, vec2(0.5, 0.5), zw, vec2(1.0, 1.0));
#else
  setVertex(v, vec2(-0.5, -0.5), zw, vec2(0.0, 0.0));
  emitCircleStrokeVertex(v);
  setVertex(v, vec2(-0.5, 0.5), zw, vec2(0.0, 1.0));
  emitCircleStrokeVertex(v);
  setVertex(v, vec2(0.5, -0.5), zw, vec2(1.0, 0.0));
  emitCircleStrokeVertex(v);
  setVertex(v, vec2(0.5, 0.5), zw, vec2(1.0, 1.0));
  emitCircleStrokeVertex(v);
#endif
  EndPrimitive();
}

void emitSquare() {
  Vertex verts[4];
  vec2 zw = gl_in[0].gl_Position.zw;
  setVertex(verts[0], vec2(-0.5, -0.5), zw, vec2(0.0, 0.0));
  setVertex(verts[1], vec2(0.5, -0.5), zw, vec2(1.0, 0.0));
  setVertex(verts[2], vec2(0.5, 0.5), zw, vec2(1.0, 1.0));
  setVertex(verts[3], vec2(-0.5, 0.5), zw, vec2(0.0, 1.0));
#if isFillPass == 1
  emitVertexStruct(verts[0]);
  emitVertexStruct(verts[3]);
  emitVertexStruct(verts[1]);
  emitVertexStruct(verts[2]);
  EndPrimitive();
#else
  renderPolyStroke(verts[0], verts[1], verts[2], verts[3]);
  renderPolyStroke(verts[1], verts[2], verts[3], verts[0]);
  renderPolyStroke(verts[2], verts[3], verts[0], verts[1]);
  renderPolyStroke(verts[3], verts[0], verts[1], verts[2]);
#endif
}

void emitCross() {
  Vertex verts[12];
  vec2 zw = gl_in[0].gl_Position.zw;
  setVertex(verts[0], vec2(-0.1667, -0.5), zw, vec2(0.3333, 0.0));
  setVertex(verts[1], vec2(0.1667, -0.5), zw, vec2(0.6667, 0.0));
  setVertex(verts[2], vec2(0.1667, -0.1667), zw, vec2(0.6667, 0.3333));
  setVertex(verts[3], vec2(0.5, -0.1667), zw, vec2(1.0, 0.3333));
  setVertex(verts[4], vec2(0.5, 0.1667), zw, vec2(1.0, 0.6667));
  setVertex(verts[5], vec2(0.1667, 0.1667), zw, vec2(0.6667, 0.6667));
  setVertex(verts[6], vec2(0.1667, 0.5), zw, vec2(0.6667, 1.0));
  setVertex(verts[7], vec2(-0.1667, 0.5), zw, vec2(0.3333, 1.0));
  setVertex(verts[8], vec2(-0.1667, 0.1667), zw, vec2(0.3333, 0.6667));
  setVertex(verts[9], vec2(-0.5, 0.1667), zw, vec2(0.0, 0.6667));
  setVertex(verts[10], vec2(-0.5, -0.1667), zw, vec2(0.0, 0.3333));
  setVertex(verts[11], vec2(-0.1667, -0.1667), zw, vec2(0.3333, 0.3333));
#if isFillPass == 1
  emitVertexStruct(verts[0]);
  emitVertexStruct(verts[11]);
  emitVertexStruct(verts[1]);
  emitVertexStruct(verts[2]);
  EndPrimitive();
  emitVertexStruct(verts[10]);
  emitVertexStruct(verts[9]);
  emitVertexStruct(verts[3]);
  emitVertexStruct(verts[4]);
  EndPrimitive();
  emitVertexStruct(verts[8]);
  emitVertexStruct(verts[7]);
  emitVertexStruct(verts[5]);
  emitVertexStruct(verts[6]);
  EndPrimitive();
#else
// TODO(croot): uncommenting the following results in a shader linking
// error on my macbook laptop's GeForce GT 750M graphics card:
// 'error C6033: Hardware limitation reached, can only emit 53 vertices of this size'
// Apparently trying to stroke the cross in this geometry shader hits
// the hardware's limit for vertex data that can be passed from
// the geometry shader. If we can reduce the # of vertex attributes
// that are passed, we might be able to avert that limit, but I don't
// think we can reduce the # of vertex attributes due to the way we
// render strokes currently.
// We may not be able to render the shapes this way. We may need to
// run a pass per shape type
//
//   renderPolyStroke(verts[0], verts[1], verts[2], verts[3]);
//   renderPolyStroke(verts[1], verts[2], verts[3], verts[4]);
//   renderPolyStroke(verts[2], verts[3], verts[4], verts[5]);
//   renderPolyStroke(verts[3], verts[4], verts[5], verts[6]);
//   renderPolyStroke(verts[4], verts[5], verts[6], verts[7]);
//   renderPolyStroke(verts[5], verts[6], verts[7], verts[8]);
//   renderPolyStroke(verts[6], verts[7], verts[8], verts[9]);
//   renderPolyStroke(verts[7], verts[8], verts[9], verts[10]);
//   renderPolyStroke(verts[8], verts[9], verts[10], verts[11]);
//   renderPolyStroke(verts[9], verts[10], verts[11], verts[0]);
//   renderPolyStroke(verts[10], verts[11], verts[0], verts[1]);
//   renderPolyStroke(verts[11], verts[0], verts[1], verts[2]);
#endif
}

void emitDiamond() {
  Vertex verts[4];
  vec2 zw = gl_in[0].gl_Position.zw;
  setVertex(verts[0], vec2(0.0, -0.5), zw, vec2(0.5, 0.0));
  setVertex(verts[1], vec2(0.5, 0.0), zw, vec2(1.0, 0.5));
  setVertex(verts[2], vec2(0.0, 0.5), zw, vec2(0.5, 1.0));
  setVertex(verts[3], vec2(-0.5, 0.0), zw, vec2(0.0, 0.5));
#if isFillPass == 1
  emitVertexStruct(verts[0]);
  emitVertexStruct(verts[3]);
  emitVertexStruct(verts[1]);
  emitVertexStruct(verts[2]);
  EndPrimitive();
#else
  renderPolyStroke(verts[0], verts[1], verts[2], verts[3]);
  renderPolyStroke(verts[1], verts[2], verts[3], verts[0]);
  renderPolyStroke(verts[2], verts[3], verts[0], verts[1]);
  renderPolyStroke(verts[3], verts[0], verts[1], verts[2]);
#endif
}

void emitTriangleUp() {
  Vertex verts[3];
  vec2 zw = gl_in[0].gl_Position.zw;
  setVertex(verts[0], vec2(-0.5, -0.5), zw, vec2(0.0, 0.0));
  setVertex(verts[1], vec2(0.5, -0.5), zw, vec2(1.0, 0.0));
  setVertex(verts[2], vec2(0.0, 0.5), zw, vec2(0.5, 1.0));
#if isFillPass == 1
  emitVertexStruct(verts[0]);
  emitVertexStruct(verts[2]);
  emitVertexStruct(verts[1]);
  EndPrimitive();
#else
  renderPolyStroke(verts[0], verts[1], verts[2], verts[0]);
  renderPolyStroke(verts[1], verts[2], verts[0], verts[1]);
  renderPolyStroke(verts[2], verts[0], verts[1], verts[2]);
#endif
}

void emitTriangleDown() {
  Vertex verts[3];
  vec2 zw = gl_in[0].gl_Position.zw;
  setVertex(verts[0], vec2(0.0, -0.5), zw, vec2(0.5, 0.0));
  setVertex(verts[1], vec2(0.5, 0.5), zw, vec2(1.0, 1.0));
  setVertex(verts[2], vec2(-0.5, 0.5), zw, vec2(0.0, 1.0));
#if isFillPass == 1
  emitVertexStruct(verts[0]);
  emitVertexStruct(verts[2]);
  emitVertexStruct(verts[1]);
  EndPrimitive();
#else
  renderPolyStroke(verts[0], verts[1], verts[2], verts[0]);
  renderPolyStroke(verts[1], verts[2], verts[0], verts[1]);
  renderPolyStroke(verts[2], verts[0], verts[1], verts[2]);
#endif
}

void emitTriangleRight() {
  Vertex verts[3];
  vec2 zw = gl_in[0].gl_Position.zw;
  setVertex(verts[0], vec2(-0.5, -0.5), zw, vec2(0.0, 0.0));
  setVertex(verts[1], vec2(0.5, 0.0), zw, vec2(1.0, 0.5));
  setVertex(verts[2], vec2(-0.5, 0.5), zw, vec2(0.0, 1.0));
#if isFillPass == 1
  emitVertexStruct(verts[0]);
  emitVertexStruct(verts[2]);
  emitVertexStruct(verts[1]);
  EndPrimitive();
#else
  renderPolyStroke(verts[0], verts[1], verts[2], verts[0]);
  renderPolyStroke(verts[1], verts[2], verts[0], verts[1]);
  renderPolyStroke(verts[2], verts[0], verts[1], verts[2]);
#endif
}

void emitTriangleLeft() {
  Vertex verts[3];
  vec2 zw = gl_in[0].gl_Position.zw;
  setVertex(verts[0], vec2(0.5, -0.5), zw, vec2(1.0, 0.0));
  setVertex(verts[1], vec2(0.5, 0.5), zw, vec2(1.0, 1.0));
  setVertex(verts[2], vec2(-0.5, 0.0), zw, vec2(0.0, 0.5));
#if isFillPass == 1
  emitVertexStruct(verts[0]);
  emitVertexStruct(verts[2]);
  emitVertexStruct(verts[1]);
  EndPrimitive();
#else
  renderPolyStroke(verts[0], verts[1], verts[2], verts[0]);
  renderPolyStroke(verts[1], verts[2], verts[0], verts[1]);
  renderPolyStroke(verts[2], verts[0], verts[1], verts[2]);
#endif
}

void emitHexagonHoriz() {
  Vertex verts[6];
  vec2 zw = gl_in[0].gl_Position.zw;
  setVertex(verts[0], vec2(0.0, -0.5), zw, vec2(0.5, 0.0));
  setVertex(verts[1], vec2(0.5, -0.25), zw, vec2(1.0, 0.25));
  setVertex(verts[2], vec2(0.5, 0.25), zw, vec2(1.0, 0.75));
  setVertex(verts[3], vec2(0.0, 0.5), zw, vec2(0.5, 1.0));
  setVertex(verts[4], vec2(-0.5, 0.25), zw, vec2(0.0, 0.75));
  setVertex(verts[5], vec2(-0.5, -0.25), zw, vec2(0.0, 0.25));
#if isFillPass == 1
  emitVertexStruct(verts[0]);
  emitVertexStruct(verts[5]);
  emitVertexStruct(verts[1]);
  EndPrimitive();
  emitVertexStruct(verts[5]);
  emitVertexStruct(verts[4]);
  emitVertexStruct(verts[1]);
  emitVertexStruct(verts[2]);
  EndPrimitive();
  emitVertexStruct(verts[4]);
  emitVertexStruct(verts[3]);
  emitVertexStruct(verts[2]);
  EndPrimitive();
#else
//   renderPolyStroke(verts[0], verts[1], verts[2], verts[3]);
//   renderPolyStroke(verts[1], verts[2], verts[3], verts[4]);
//   renderPolyStroke(verts[2], verts[3], verts[4], verts[5]);
//   renderPolyStroke(verts[3], verts[4], verts[5], verts[0]);
//   renderPolyStroke(verts[4], verts[5], verts[0], verts[1]);
//   renderPolyStroke(verts[5], verts[0], verts[1], verts[2]);
#endif
}

void emitHexagonVert() {
  Vertex verts[6];
  vec2 zw = gl_in[0].gl_Position.zw;
  setVertex(verts[0], vec2(-0.5, 0.0), zw, vec2(0.0, 0.5));
  setVertex(verts[1], vec2(-0.25, -0.5), zw, vec2(0.25, 0.0));
  setVertex(verts[2], vec2(0.25, -0.5), zw, vec2(0.75, 0.0));
  setVertex(verts[3], vec2(0.5, 0.0), zw, vec2(1.0, 0.5));
  setVertex(verts[4], vec2(0.25, 0.5), zw, vec2(0.75, 1.0));
  setVertex(verts[5], vec2(-0.25, 0.5), zw, vec2(0.25, 1.0));
#if isFillPass == 1
  emitVertexStruct(verts[0]);
  emitVertexStruct(verts[5]);
  emitVertexStruct(verts[1]);
  EndPrimitive();
  emitVertexStruct(verts[1]);
  emitVertexStruct(verts[5]);
  emitVertexStruct(verts[2]);
  emitVertexStruct(verts[4]);
  EndPrimitive();
  emitVertexStruct(verts[2]);
  emitVertexStruct(verts[4]);
  emitVertexStruct(verts[3]);
  EndPrimitive();
#else
//   renderPolyStroke(verts[0], verts[1], verts[2], verts[3]);
//   renderPolyStroke(verts[1], verts[2], verts[3], verts[4]);
//   renderPolyStroke(verts[2], verts[3], verts[4], verts[5]);
//   renderPolyStroke(verts[3], verts[4], verts[5], verts[0]);
//   renderPolyStroke(verts[4], verts[5], verts[0], verts[1]);
//   renderPolyStroke(verts[5], verts[0], verts[1], verts[2]);
#endif
}

void main() {
  if (gColor[0].a != 0.0) {
    fPrimitiveId = gPrimitiveId[0];
    fColor = gColor[0];
    fShapeType = gShapeType[0];
    if (fShapeType == 0) {
      emitCircle();
    } else if (fShapeType == 1) {
      emitSquare();
    } else if (fShapeType == 2) {
      emitCross();
    } else if (fShapeType == 3) {
      emitDiamond();
    } else if (fShapeType == 4) {
      emitTriangleUp();
    } else if (fShapeType == 5) {
      emitTriangleDown();
    } else if (fShapeType == 6) {
      emitTriangleRight();
    } else if (fShapeType == 7) {
      emitTriangleLeft();
    } else if (fShapeType == 8) {
      emitHexagonHoriz();
    } else if (fShapeType == 9) {
      emitHexagonVert();
    }
  }
})glsl";

}  // namespace QueryRenderer

#endif  // SYMBOLDYNAMICTEMPLATE_GEOM_H_
