// FRAGMENT SHADER
#include <Marks/fastSymbolDefines.glsl>

#define USING_GEOM_SHADER <usingGeomShader>
#define IS_MULTISAMPLING <isMultiSampling>

#if IS_MULTISAMPLING == 1
#define DISCARD_SAFETY_PAD 1.0
#else
#define DISCARD_SAFETY_PAD 0.0
#endif

#define DO_SMOOTHING 0
#define USE_SEGMENT_DEBUG_COLORS 0

layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out int tableId;

#define numid <numid>

// table data
layout(std140) uniform FAST_SYMBOL_FRAG_UBO_TYPE {
  int uTableId;
  int uDataId;
  int uNodeIdx;
};

layout(std140) uniform SYMBOL_DEF_UBO_TYPE {
  uint uSymbolFlags[NUM_SYMBOL_TYPES];
  uint uVertCounts[NUM_SYMBOL_TYPES];
  uint uVertOffsets[NUM_SYMBOL_TYPES];
  vec2 uSymbolVerts[<numSymbolVerts>];
};

layout(location = 0) flat in uint64_t fId;
// location 1 reserved for accumIdx injection
// symbol inputs
#if USING_GEOM_SHADER == 1
layout(location = 2) in vec2 fUV;
#endif
layout(location = 3) flat in uint fShapeType;
layout(location = 4) flat in vec4 fSymbolScale;
layout(location = 5) flat in float fPointSize;

layout(location = 6) flat in vec4 fFillColor;
layout(location = 7) flat in vec4 fStrokeColor;
layout(location = 8) flat in float fStrokeWidth;
layout(location = 9) flat in float fApproxMaxCoverage;

// Stub for color mapping function (dynamically bound)
vec4 mapDistanceToColor(in float, in bool) {return vec4(0);}

#if USE_SEGMENT_DEBUG_COLORS
const vec3 debug_colors[4] = {vec3(1,0,0), vec3(0,1,0), vec3(0,0,1), vec3(1,0,1)};
#endif

float squaredDistPtToLine(vec2 p, vec2 a, vec2 b, out bool isSegInterior) {
  vec2 d = b - a;
  vec2 pma = p - a;
  float t = dot(d, pma);

  if (t <= 0.0) {
    // a is closer to p
    isSegInterior = false;
    return dot(pma, pma);
  }

  float dd = dot(d, d);
  if (t >= dd) {
    // b is closest to P
    isSegInterior = false;
    vec2 pmb = p - b;
    return dot(pmb, pmb);
  }

  // closest point is interior to segment
  isSegInterior = true;
  return dot(pma, pma) - t * t / dd;
}

float pdot(vec2 a, vec2 b, vec2 c) {
  return (a.x - c.x) * (b.y - c.y) - (b.x - c.x) * (a.y - c.y);
}

bool isOutsideTriangle(vec2 p, int offset) {
  // handles CW and CCW winding
  // TODO(scb): early outs are possible at each step if winding
  // order is non-variable
  bool b1 = (pdot(p, uSymbolVerts[offset] * fSymbolScale.xy, uSymbolVerts[offset+1] * fSymbolScale.xy) < 0.0);
  bool b2 = (pdot(p, uSymbolVerts[offset+1] * fSymbolScale.xy, uSymbolVerts[offset+2] * fSymbolScale.xy) < 0.0);
  bool b3 = (pdot(p, uSymbolVerts[offset+2] * fSymbolScale.xy, uSymbolVerts[offset] * fSymbolScale.xy) < 0.0);

  return !((b1 == b2) && (b2 == b3));
}

bool isOutsideLine(vec2 p, vec2 a, vec2 b) {
  // TODO(scb): this could be merged with squaredDistPtToLine to save some
  // flops, but the current separation provides a bit more clarity. Would need
  // implementation and measuring to make sure it's a net win
  float s = sign((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x));
  return (s > 0.0) ? true : false;
}

// 2015-09     Original Paper          by Luc. Maisonobe   https://www.spaceroots.org/documents/distance/distance-to-ellipse.pdf
// 2017-08-27  Python Code             by Carl Chatfield   https://wet-robots.ghost.io/simple-method-for-distance-to-ellipse/
// 2017-11-10  Trig-Free Optimization  by Adrian Stephens  https://github.com/0xfaded/ellipse_demo/issues/1
// 2018-07-12  C# Code for Unity3D     by Johannes Peter   https://gist.github.com/JohannesMP/777bdc8e84df6ddfeaa4f0ddb1c7adb3

// Finds closest point on an ellipse centered at the origin
vec2 ellipsePoint(in vec2 p, float semiMajor, float semiMinor) {
  float px = abs(p.x);
  float py = abs(p.y);

  float a = semiMajor;
  float b = semiMinor;

  float tx = 0.70710678118;
  float ty = 0.70710678118;

  float x, y, ex, ey, rx, ry, qx, qy, r, q, t = 0;

  for (int i = 0; i < 3; i++) {
    x = a * tx;
    y = b * ty;

    ex = (a * a - b * b) * (tx * tx * tx) / a;
    ey = (b * b - a * a) * (ty * ty * ty) / b;

    rx = x - ex;
    ry = y - ey;

    qx = px - ex;
    qy = py - ey;

    r = sqrt(rx * rx + ry * ry);
    q = sqrt(qy * qy + qx * qx);

    tx = min(1, max(0, (qx * r / q + ex) / a));
    ty = min(1, max(0, (qy * r / q + ey) / b));

    t = sqrt(tx * tx + ty * ty);

    tx /= t;
    ty /= t;
  }
  return vec2(a * tx * sign(p.x), b * ty * sign(p.y));
}

vec4 getFragColor(in vec4 tempColor) {
  return tempColor;
}

void main(void) {
  uint symbolFlags = uSymbolFlags[fShapeType];

#if USING_GEOM_SHADER == 1
  vec2 p = fUV;
#else
  vec2 p = gl_PointCoord;
#endif

#if IS_MULTISAMPLING == 1
  float pixsize = 1.0 / fPointSize;
  p = (p * 2.0 - vec2(1.0)) + ((gl_SamplePosition - vec2(0.5)) * pixsize);
#else
  p = p * 2.0 - vec2(1.0);
#endif

  bool isOutside = true;
  int closestSegment = 0;

  // TODO(scb): This is still too branchy. We really have 3 classes
  // of shapes: circle, symmetric line segments with no acute angles, and
  // triangles. We should be able to switch on that class and fold the
  // inside/outside determination into the distance calculation. For now
  // performance is sufficient but this is worth exploring in the future
  float dpix;
  if (fShapeType == CIRCLE) {
    float d = length(p * fSymbolScale.xy);
    if (d > 1.0) {
      isOutside = true;
    } else {
      isOutside = false;
    }

    vec2 strokeCenter;
    if (abs(fSymbolScale.z - fSymbolScale.w) > 0.01) {
      strokeCenter = ellipsePoint(p, fSymbolScale.z, fSymbolScale.w);
    } else {
      strokeCenter = normalize(p) * fSymbolScale.zw;
    }
    dpix = distance(p, strokeCenter) * fPointSize;
  } else {
    int segmentCount = int(uVertCounts[fShapeType]);
    int vertStart = int(uVertOffsets[fShapeType]);
    int vertEnd = vertStart + segmentCount;

    float dist = 2.0;
    if ((symbolFlags & FLAG_XY_SYMMETRY) == FLAG_XY_SYMMETRY) {
      p = abs(p);
    }
    else if ((symbolFlags & FLAG_X_SYMMETRY) == FLAG_X_SYMMETRY) {
      p.x = abs(p.x);
    }

    if ((symbolFlags & FLAG_ROBUST_INOUT_TEST) == FLAG_ROBUST_INOUT_TEST) {
      // Find the closest segment regardless of where on the segment (interior
      // or endpoint)for stroke, and the next closest segment where the closest
      // point is on the interior of the line segment (not the endpoint)
      // To determine inside or outside, only consider either line segment if the
      // closest point on the line was an interior point. If neither line segment
      // qualifies, we're outside the shape, otherwise we're outside only if we're
      // outside the acceptable line segment candidate(s)
      int segId[2] = {-1, -1};   // initialize to -1 to indicate not interior to line segment
      float segDist[2] = {2, 2}; // Ensure min segment distances start outside the billboard
      for (int i = vertStart; i < vertEnd; i++) {
        bool isSegInterior = false;
        float d = squaredDistPtToLine(p, uSymbolVerts[i] * fSymbolScale.xy, uSymbolVerts[i + 1] * fSymbolScale.xy, isSegInterior);
        if (d < segDist[0]) {
          segDist[0] = d;
          if (isSegInterior) {
            segId[0] = i;
          }
        } else if (isSegInterior && (d < segDist[1])) {
          segDist[1] = d;
          segId[1] = i;
        }
      }
      dist = segDist[0];
      closestSegment = segId[0];
      isOutside = true;
      if (segId[0] != -1) {
        isOutside = isOutsideLine(p, uSymbolVerts[segId[0]] * fSymbolScale.xy, uSymbolVerts[segId[0] + 1] * fSymbolScale.xy);
      }
      if (segId[1] != -1) {
        isOutside = isOutside || isOutsideLine(p, uSymbolVerts[segId[1]] * fSymbolScale.xy, uSymbolVerts[segId[1] + 1] * fSymbolScale.xy);
      }
    } else {
      // Find the closest line segment, and check which side we're on to determine inside / outside
      // regardless of whether the closest point on the line is interior or an end point
      for (int i = vertStart; i < vertEnd; i++) {
        bool isSegInterior = false; // unused in this branch
        float segDist = squaredDistPtToLine(p, uSymbolVerts[i] * fSymbolScale.xy, uSymbolVerts[i + 1] * fSymbolScale.xy, isSegInterior);
        if (segDist < dist) {
          dist = segDist;
          closestSegment = i;
        }
      }
      if ((symbolFlags & FLAG_TRIANGLE) == FLAG_TRIANGLE) {
        isOutside = isOutsideTriangle(p, vertStart);
      } else {
        isOutside = isOutsideLine(p, uSymbolVerts[closestSegment] * fSymbolScale.xy, uSymbolVerts[closestSegment + 1] * fSymbolScale.xy);
      }
    }
    dpix = sqrt(max(0.0, dist)) * fPointSize;
  }

  // TODO(scb): switch to using squared distances
  vec4 tempColor = mapDistanceToColor(dpix, isOutside);
  #if USE_SEGMENT_DEBUG_COLORS
  color = vec4(debug_colors[closestSegment], 1.0);
  #endif
  color = getFragColor(tempColor);

  // TODO(scb): unpackUint2x32 does not seem to work with the Spir-v toolchain, though it is supported
  // and the generated Spir-V looks reasonable. Bug? See [BE-3514].
  // uvec2 vals = unpackUint2x32(fId);
  // idA = vals[0];
  // idB = vals[1];
  idA = uint32_t(fId);
  idB = uint32_t(uint64_t(fId) >> uint64_t(32));
  tableId = sign(uTableId) * ((abs(uTableId + 1) << 17) | ((uDataId + 1) << 12) | (uNodeIdx + 1));
}

//
// Distance -> Color maps
//

// Fill and Stroke enabled
const vec4 transparent = vec4(0);
vec4 mapDistanceToColorFillAndStroke(in float dpix, in bool isOutside) {
#if DO_SMOOTHING
  if (isOutside && (dpix > fStrokeWidth + DISCARD_SAFETY_PAD)) {
    discard;
  }
  float blend = (1.0 - smoothstep(fStrokeWidth - 0.5, fStrokeWidth + 0.5, dpix)) * min(fStrokeWidth, 1.0);
  return mix(isOutside ? transparent:fFillColor, fStrokeColor, blend) * fApproxMaxCoverage;
#else
    // be sure we are completely out of the pixel before discarding else other samples may be discarded
  if (isOutside) {
    if (dpix > (fStrokeWidth + DISCARD_SAFETY_PAD)) {
      discard;
    }
    return (dpix > fStrokeWidth ? transparent : fStrokeColor) * fApproxMaxCoverage;
  }
  return (dpix > fStrokeWidth ? fFillColor : fStrokeColor) * fApproxMaxCoverage;
#endif
}

// Fill only
vec4 mapDistanceToColorFill(in float dpix, in bool isOutside) {
#if DO_SMOOTHING
  if (isOutside) {
    if (dpix > DISCARD_SAFETY_PAD) {
      discard;
    }
    dpix = -dpix;
  }
  dpix += 0.5;
  return fFillColor * smoothstep(0.0, 1.0, dpix) * fApproxMaxCoverage;
#else
  if (isOutside) {
    // be sure we are completely out of the pixel before discarding else other samples may be discarded
    if (dpix > DISCARD_SAFETY_PAD) {
      discard;
    }
    if (dpix > 0.0) {
      return transparent;
    }
  }
  return fFillColor * fApproxMaxCoverage;
#endif
}

// Stroke only
vec4 mapDistanceToColorStroke(in float dpix, in bool isOutside) {
#if DO_SMOOTHING
  if (dpix > fStrokeWidth + DISCARD_SAFETY_PAD) {
    discard;
  }
 float blend = (1.0 - smoothstep(fStrokeWidth - 0.5, fStrokeWidth + 0.5, dpix)) * min(fStrokeWidth, 1.0);
 return fStrokeColor * blend;
#else
    // be sure we are completely out of the pixel before discarding else other samples may be discarded
  if (dpix > (fStrokeWidth + DISCARD_SAFETY_PAD)) {
    discard;
  }
  if (dpix < fStrokeWidth) {
    return fStrokeColor;
  }
  return transparent;
#endif
}

//
// accumulation mappers
//
const vec4 white = vec4(1);
// Fill and Stroke enabled
vec4 mapDistanceToAccumFillAndStroke(in float dpix, in bool isOutside) {
  if (isOutside && (dpix > fStrokeWidth)) {
    discard;
  }
  return white;
}

// Fill only
vec4 mapDistanceToAccumFill(in float dpix, in bool isOutside) {
  if (isOutside) {
    discard;
  }
  return white;
}

// Stroke only
vec4 mapDistanceToAccumStroke(in float dpix, in bool isOutside) {
  if (dpix > fStrokeWidth) {
    discard;
  }
  return white;
}
