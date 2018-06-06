#ifndef FASTSYMBOLTEMPLATE_FRAG_H_
#define FASTSYMBOLTEMPLATE_FRAG_H_

#include <string>

namespace QueryRenderer {
struct FastSymbolTemplate_Frag {
  static const std::string source;
};

const std::string FastSymbolTemplate_Frag::source =
R"glsl(
// FRAGMENT SHADER
#version 450 core

#define DO_SMOOTHING 0
#define MAX_SYMBOL_VERTS 5

#define FLAG_SYMMETRY (1 << 0)
#define FLAG_CIRCLE (1 << 1)
#define FLAG_TRIANGLE (1 << 2)

layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out int tableId;

#define inTid <inTidType>
#define inTidEnum <inTidEnum>

// table data
uniform int uTableId;
uniform int uDataId;
uniform int uNodeIdx;
flat in inTid fId;

// symbol inputs
flat in vec2 fSymbolVerts[MAX_SYMBOL_VERTS];
flat in int fSegmentCount;
flat in int fSymbolFlags;
flat in float fPointSize;

flat in vec4 fFillColor;
flat in vec4 fStrokeColor;
flat in float fStrokeWidth;
flat in float fApproxMaxCoverage;

subroutine vec4 MapDistanceToColorSubroutine(in float, in bool);
subroutine uniform MapDistanceToColorSubroutine mapDistanceToColor;

float squaredDistPtToLine(vec2 p, vec2 a, vec2 b) {
  vec2 d = b - a;
  vec2 pma = p - a;
  float t = dot(d, pma);

  if (t <= 0.0) {
    // a is closer to p
    return dot(pma, pma);
  }

  float dd = dot(d, d);
  if (t >= dd) {
    // b is closest to P
    vec2 pmb = p - b;
    return dot(pmb, pmb);
  }

  // closest point is interior to segment
  return dot(pma, pma) - t * t / dd;
}

float pdot(vec2 a, vec2 b, vec2 c) {
  return (a.x - c.x) * (b.y - c.y) - (b.x - c.x) * (a.y - c.y);
}

bool isOutsideTriangle(vec2 p) {
  // handles CW and CCW winding
  // TODO(scb): early outs are possible at each step if winding
  // order is non-variable
  bool b1 = (pdot(p, fSymbolVerts[0], fSymbolVerts[1]) < 0.0);
  bool b2 = (pdot(p, fSymbolVerts[1], fSymbolVerts[2]) < 0.0);
  bool b3 = (pdot(p, fSymbolVerts[2], fSymbolVerts[0]) < 0.0);

  return !((b1 == b2) && (b2 == b3));
}

bool isOutsideLine(vec2 p, vec2 a, vec2 b) {
  // TODO(scb): this could be merged with squaredDistPtToLine to save some
  // flops, but the current separation provides a bit more clarity. Would need
  // implementation and measuring to make sure it's a net win
  float s = sign((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x));
  return (s > 0.0) ? true : false;
}

vec4 getFragColor(in vec4 tempColor) {
  return tempColor;
}

void main(void) {

#if 0 // ignore sample position
  vec2 p = gl_PointCoord * 2.0 - vec2(1.0); 
#else
  float pixsize = 1.0 / fPointSize;
  vec2 p = (gl_PointCoord * 2.0 - vec2(1.0)) + ((gl_SamplePosition - vec2(0.5)) * pixsize);
#endif

  bool isOutside = true;
  int closestSegment = 0;

  // TODO(scb): This is still too branchy. We really have 3 classes
  // of shapes: circle, symmetric line segments with no acute angles, and
  // triangles. We should be able to switch on that class and fold the
  // inside/outside determination into the distance calculation. For now
  // performance is sufficient but this is worth exploring in the future
  float dpix;
  if ((fSymbolFlags & FLAG_CIRCLE) == FLAG_CIRCLE) {
    float d = length(p * fSymbolVerts[0]);
    if (d > 1.0)
      isOutside = true;
    else
      isOutside = false;

    vec2 stroke_center = normalize(p) * fSymbolVerts[1];
    dpix = distance(p, stroke_center) * fPointSize;

  } else {
    float dist = 2.0;
    if ((fSymbolFlags & FLAG_SYMMETRY) == FLAG_SYMMETRY) {
      p = abs(p);
    }

    for (int i = 0; i < fSegmentCount; i++) {
      float segDist = squaredDistPtToLine(p, fSymbolVerts[i], fSymbolVerts[i + 1]);
      if (segDist < dist) {
        dist = segDist;
        closestSegment = i;
      }
    }

    if ((fSymbolFlags & FLAG_TRIANGLE) == FLAG_TRIANGLE) {
      isOutside = isOutsideTriangle(p);
    } else {
      isOutside = isOutsideLine(p, fSymbolVerts[closestSegment], fSymbolVerts[closestSegment + 1]);
    }
    dpix = sqrt(dist) * fPointSize;
  }

  // TODO(scb): switch to using squared distances
  vec4 tempColor = mapDistanceToColor(dpix, isOutside);
  color = getFragColor(tempColor);

#if inTidEnum == UNSIGNED_INT64_NV
  uvec2 vals = unpackUint2x32(fId);
  idA = vals[0];
  idB = vals[1];
#elif inTidEnum == INT64_NV
  ivec2 vals = unpackInt2x32(fId);
  idA = uint(vals[0]);
  idB = uint(vals[1]);
#else
  idA = fId;
  idB = 0;
#endif
  tableId = sign(uTableId) * ((abs(uTableId + 1) << 17) | ((uDataId + 1) << 12) | (uNodeIdx + 1));
}

const vec4 transparent = vec4(0);
subroutine(MapDistanceToColorSubroutine) vec4 mapDistanceToColorBoth(in float dpix, in bool isOutside) {
#if DO_SMOOTHING  
  if (isOutside && (dpix > fStrokeWidth + 1.0)) {
    discard;
  }
  float blend = (1.0 - smoothstep(fStrokeWidth - 0.5, fStrokeWidth + 0.5, dpix)) * min(fStrokeWidth, 1.0);
  return mix(isOutside ? transparent:fFillColor, fStrokeColor, blend) * fApproxMaxCoverage;
#else 
    // be sure we are completely out of the pixel before discarding else other samples may be discarded
  if (isOutside) {
      if (dpix > (fStrokeWidth + 1.0)) {
        discard;
      }
      return (dpix > fStrokeWidth ? transparent : fStrokeColor) * fApproxMaxCoverage;
  }
  return (dpix > fStrokeWidth ? fFillColor : fStrokeColor) * fApproxMaxCoverage;
#endif
}

subroutine(MapDistanceToColorSubroutine) vec4 mapDistanceToColorFill(in float dpix, in bool isOutside) {
#if DO_SMOOTHING
  if (isOutside) {
    if (dpix > 1.0) {
      discard;
    }
    dpix = -dpix;
  }
  dpix += 0.5;
  return fFillColor * smoothstep(0.0, 1.0, dpix) * fApproxMaxCoverage;
#else 
  if (isOutside) {
    // be sure we are completely out of the pixel before discarding else other samples may be discarded
    if (dpix > 1.0) {
      discard;
    }
    if (dpix > 0.0) {
      return transparent;
    }
  }
  return fFillColor * fApproxMaxCoverage;
#endif
}

subroutine(MapDistanceToColorSubroutine) vec4 mapDistanceToColorStroke(in float dpix, in bool isOutside) {
#if DO_SMOOTHING
 if (dpix > fStrokeWidth + 1.0) {
   discard;
 }
 float blend = (1.0 - smoothstep(fStrokeWidth - 0.5, fStrokeWidth + 0.5, dpix)) * min(fStrokeWidth, 1.0);
 return fStrokeColor * blend;
#else
    // be sure we are completely out of the pixel before discarding else other samples may be discarded
  if (dpix > (fStrokeWidth + 1.0)) {
    discard;
  }
  if (dpix < fStrokeWidth) {
    return fStrokeColor;
  }
  return transparent;
#endif
}
)glsl";

}  // namespace QueryRenderer

#endif  // FASTSYMBOLTEMPLATE_FRAG_H_
