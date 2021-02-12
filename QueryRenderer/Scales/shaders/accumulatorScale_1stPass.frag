// BEGIN SCALE accumulatorScale_1stPass.frag

#define numAccumTextures_<name> <numAccumTextures>
layout(r32ui) uniform coherent restrict uimage2DArray inTxArrayPixelCounter;
layout(location = 1) flat in int accumIdx;

// stub
void accumulate() {}

void minMaxBlendAccumulate() {
    uint currIdx = accumIdx / 2;
    uint shiftIdx = accumIdx % uint(2);
    uint shift = shiftIdx * 16;

    uint incr = 1 << shift;
    imageAtomicAdd(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, currIdx), incr);
}

void pctAccumulate() {
    ivec2 loc = ivec2(gl_FragCoord.xy);
    imageAtomicAdd(inTxArrayPixelCounter, ivec3(loc, 0), 1);
#if numAccumTextures_<name> > 1
    if (accumIdx == 0) {
        imageAtomicAdd(inTxArrayPixelCounter, ivec3(loc, 1), 1);
    }
#endif
}

void densityAccumulate() {
    // NOTE: accumIdx should always be 0 in the density case
    imageAtomicAdd(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, 0), 1);
}

vec4 getFragColor(in vec4 originalColor) {
    // NOTE: originalColor allows implementing getFragColor as a passthrough for
    // complex fragment shaders like the procedural symbols, after they perform
    // color computation but before writing the final fragment color.
    accumulate();
    return vec4(0,0,0,0);
}

// END SCALE accumulatorScale_1stPass.frag
