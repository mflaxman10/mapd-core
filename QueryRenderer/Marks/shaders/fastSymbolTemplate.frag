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
#define USE_CROSSINGS_TEST 0 // Use crossings instead of winding number

layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out int tableId;

#define numid <numid>

// table data
layout(<uniformBufferMemoryLayout>) uniform FAST_SYMBOL_FRAG_UBO_TYPE {
  int uTableId;
  int uDataId;
  int uNodeIdx;
};

layout(<uniformBufferMemoryLayout>) uniform SYMBOL_DEF_UBO_TYPE {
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

float pdot(in vec2 a, in vec2 b, in vec2 c) {
  return (a.x - c.x) * (b.y - c.y) - (b.x - c.x) * (a.y - c.y);
}

bool is_outside_triangle(in vec2 p, in int offset) {
  // handles CW and CCW winding
  // TODO(scb): early outs are possible at each step if winding
  // order is non-variable
  bool b1 = (pdot(p, uSymbolVerts[offset] * fSymbolScale.xy, uSymbolVerts[offset+1] * fSymbolScale.xy) < 0.0);
  bool b2 = (pdot(p, uSymbolVerts[offset+1] * fSymbolScale.xy, uSymbolVerts[offset+2] * fSymbolScale.xy) < 0.0);
  bool b3 = (pdot(p, uSymbolVerts[offset+2] * fSymbolScale.xy, uSymbolVerts[offset] * fSymbolScale.xy) < 0.0);

  return !((b1 == b2) && (b2 == b3));
}

float is_left_of_segment(in vec2 p, in vec2 a, in vec2 b) {
  return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

// branch free distance to line segment (squared)
// based on Inigo Quilez equation derived here https://www.youtube.com/watch?v=PMltMdi1Wzg
float squared_dist_to_segment(in vec2 p, in vec2 a, in vec2 b) {
  float h = min(1.0,
            max(0.0,
                dot(p-a, b-a) /
                dot(b-a, b-a)));
  vec2 v = p-a-(b-a)*h;
  return dot(v,v); // distance squared
}

#if USE_CROSSINGS_TEST == 0
// Get the winding number for p
// returns 0 if point is outside shape
// squared distance is returned in dist_squared
float get_winding_number(in vec2 p, in int first_vert, in int last_vert, out float dist_squared) {
  float wn = 0.0;
  dist_squared = 2.0; // max computed distance is ~1.0 so this guarantees min is less
  vec2 b = uSymbolVerts[first_vert] * fSymbolScale.xy;
  for(int i=first_vert; i<last_vert; i++) {
    vec2 a = b;
    b = uSymbolVerts[i+1] * fSymbolScale.xy;
    if (a.y <= p.y) {
      if (b.y > p.y) {
        // if (is_left_of_segment(p, a, b) > 0.0) { wn += 1.0; }
        wn += max(sign(is_left_of_segment(p, a, b)), 0.0);
      }
    }
    else {
      if (b.y <= p.y) {
        // if (is_left_of_segment(p, a, b) < 0.0) { wn -= 1.0; }
        wn += min(sign(is_left_of_segment(p, a, b)), 0.0);
      }
    }
    // find the minimum distance to the shape
    dist_squared = min(dist_squared, squared_dist_to_segment(p, a, b));
  }
  return wn;
}

#else // USE_CROSSINGS_TEST
// Get the crossing number for p
// point is outside if the return is an even number
// squared distance is returned in dist_squared
float get_crossing_number(in vec2 p, in int first_vert, in int last_vert, out float dist_squared)
{
  float cn = 0.0;
  dist_squared = 2.0; // max computed distance is ~1.0 so this guarantees min is less
  vec2 b = uSymbolVerts[first_vert] * fSymbolScale.xy;
  for(int i=first_vert; i<last_vert; i++) {
    vec2 a = b;
    b = uSymbolVerts[i+1] * fSymbolScale.xy;
    // check if we're within the line segment in y
    if (((a.y <= p.y) && (b.y > p.y)) || ((a.y > p.y) && (b.y <= p.y))) {
      // compute x intersection
      float vt = (p.y - a.y) / (b.y - a.y);
      if (p.x < a.x + vt * (b.x - a.x)) {
        cn += 1.0;
      }
    }
    // find the minimum distance to the shape
    dist_squared = min(dist_squared, squared_dist_to_segment(p, a, b));
  }
  return cn;
}
#endif // USE_CROSSINGS_TEST

// 2015-09     Original Paper          by Luc. Maisonobe   https://www.spaceroots.org/documents/distance/distance-to-ellipse.pdf
// 2017-08-27  Python Code             by Carl Chatfield   https://wet-robots.ghost.io/simple-method-for-distance-to-ellipse/
// 2017-11-10  Trig-Free Optimization  by Adrian Stephens  https://github.com/0xfaded/ellipse_demo/issues/1
// 2018-07-12  C# Code for Unity3D     by Johannes Peter   https://gist.github.com/JohannesMP/777bdc8e84df6ddfeaa4f0ddb1c7adb3

// Finds closest point on an ellipse centered at the origin
vec2 ellipse_point(in vec2 p, in float semiMajor, in float semiMinor) {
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

  // TODO(scb): This is still too branchy. We really have 3 classes
  // of shapes: circle, symmetric line segments with no acute angles, and
  // triangles. We should be able to switch on that class and fold the
  // inside/outside determination into the distance calculation. For now
  // performance is sufficient but this is worth exploring in the future
  float dpix;
  if (fShapeType == CIRCLE) {
    float d = length(p * fSymbolScale.xy);
    if (d <= 1.0) {
      isOutside = false;
    }

    vec2 strokeCenter;
    if (abs(fSymbolScale.z - fSymbolScale.w) > 0.01) {
      strokeCenter = ellipse_point(p, fSymbolScale.z, fSymbolScale.w);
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

    if ((symbolFlags & FLAG_USE_WINDING_NUMBER_TEST) == FLAG_USE_WINDING_NUMBER_TEST) {
#if USE_CROSSINGS_TEST == 0
      float wn = get_winding_number(p, vertStart, vertEnd, dist);
      if (abs(wn) > 0.1) {
        isOutside = false;
      }
#else // USE_CROSSINGS_TEST
      float cn = get_crossing_number(p, vertStart, vertEnd, dist);
      if (mod(cn, 2.0) > 0.5) {
        isOutside = false;
      }
#endif // USE_CROSSINGS_TEST
    } else {
      // Find the closest line segment, and check which side we're on to determine inside / outside
      // regardless of whether the closest point on the line is interior or an end point
      vec2 b = uSymbolVerts[vertStart] * fSymbolScale.xy;
      int closestSegment = 0;
      for (int i = vertStart; i < vertEnd; i++) {
        vec2 a = b;
        b = uSymbolVerts[i + 1] * fSymbolScale.xy;
        float segDist = squared_dist_to_segment(p, a, b);
        if (segDist < dist) {
          dist = segDist;
          closestSegment = i;
        }
      }
      if ((symbolFlags & FLAG_TRIANGLE) == FLAG_TRIANGLE) {
        isOutside = is_outside_triangle(p, vertStart);
      } else {
        isOutside = sign(is_left_of_segment(p,
                                            uSymbolVerts[closestSegment] * fSymbolScale.xy,
                                            uSymbolVerts[closestSegment + 1] * fSymbolScale.xy)) > 0.0 ? true : false;
      }
    }
    dpix = sqrt(max(0.0, dist)) * fPointSize;
  }

  // TODO(scb): switch to using squared distances
  vec4 tempColor = mapDistanceToColor(dpix, isOutside);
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
    return transparent;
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
