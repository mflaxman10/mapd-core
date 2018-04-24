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
flat in float dP;

flat in vec4 fFillColor;
flat in vec4 fStrokeColor;
flat in float fStrokeWidth;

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
  bool b1 = (pdot(p, fSymbolVerts[0], fSymbolVerts[1]) < 0.0);
  bool b2 = (pdot(p, fSymbolVerts[1], fSymbolVerts[2]) < 0.0);
  bool b3 = (pdot(p, fSymbolVerts[2], fSymbolVerts[0]) < 0.0);

  return !((b1 == b2) && (b2 == b3));
}

bool isOutsideLine(vec2 p, vec2 a, vec2 b) {
  float s = sign((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x));
  return (s > 0.0) ? true : false;
}

vec4 getFragColor(in vec4 tempColor) {
  return tempColor;
}

void main(void) {
  vec2 p = gl_PointCoord * 2.0 - vec2(1.0);

  bool isOutside = true;
  int closestSegment = 0;

  float dpix;
  if ((fSymbolFlags & FLAG_CIRCLE) == FLAG_CIRCLE) {
    float d = length(p * fSymbolVerts[0]);
    if (d > 1.0)
      isOutside = true;
    else
      isOutside = false;

    vec2 stroke_center = normalize(p) * fSymbolVerts[1];
    dpix = distance(p, stroke_center) * dP;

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
    dpix = sqrt(dist) * dP;
  }

  // TODO(scb): convert everything to squared distances
  vec4 tempColor = mapDistanceToColor(dpix, isOutside);
  color = getFragColor(tempColor);

#if inTidEnum == UNSIGNED_INT64_NV
  uvec2 vals = unpackUint2x32(fId);
  idA = vals[0];
  idB = vals[1];
#elif inTidEnum == INV64_NV
  ivec2 vals = unpackInt2x32(fId);
  idA = uint(vals[0]);
  idB = uint(vals[1]);
#else
  // TODO(scb): without the uint cast we get a GLSL compile failure due to assigning a int64_t to a uint,
  // which is odd since the processed shader code puts us in the elif block above this comment so the GLSL
  // compiler should never see the following line in the first place!
  idA = uint(fId);
  idB = 0;
#endif
  tableId = sign(uTableId) * ((abs(uTableId + 1) << 17) | ((uDataId + 1) << 12) | (uNodeIdx + 1));
}

subroutine(MapDistanceToColorSubroutine) vec4 mapDistanceToColorBoth(in float dpix, in bool isOutside) {
  float stroke_edge = fStrokeWidth + 1.0;
  if (isOutside) {
    if (dpix > stroke_edge) {
      discard;
    } else if (dpix > fStrokeWidth) {
      float blend = 1.0 - smoothstep(fStrokeWidth, stroke_edge, dpix);
      return fStrokeColor * blend;
    } else {
      return fStrokeColor;
    }
  } else {
    if (dpix > stroke_edge) {
      return fFillColor;
    } else {
      float blend = 1.0 - smoothstep(fStrokeWidth, stroke_edge, dpix);
      return mix(fFillColor, fStrokeColor, blend);
    }
  }
}

subroutine(MapDistanceToColorSubroutine) vec4 mapDistanceToColorFill(in float dpix, in bool isOutside) {
  if (isOutside) {
    discard;
  }
  return fFillColor * (smoothstep(0.0, max(dpix, 1.0), dpix));
}

subroutine(MapDistanceToColorSubroutine) vec4 mapDistanceToColorStroke(in float dpix, in bool isOutside) {
  if (dpix > fStrokeWidth + 1.0) {
    discard;
  }
  float stroke_interior_dist = fStrokeWidth - 1.0;
  if (dpix < stroke_interior_dist) {
    return fStrokeColor;
  }
  return fStrokeColor * (1.0 - smoothstep(stroke_interior_dist, fStrokeWidth, dpix));
})glsl";

}  // namespace QueryRenderer

#endif  // FASTSYMBOLTEMPLATE_FRAG_H_
