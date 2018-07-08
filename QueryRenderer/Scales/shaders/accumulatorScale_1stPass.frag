// BEGIN SCALE accumulatorScale_1stPass.frag

#define numAccumTextures_<name> <numAccumTextures>
layout(r32ui, binding=0) uniform coherent uimage2D inTxPixelCounter[numAccumTextures_<name>];
flat in int accumIdx;

subroutine void AccumulatorFunc();
subroutine uniform AccumulatorFunc accumulate;

subroutine(AccumulatorFunc) void minMaxBlendAccumulate() {
    uint currIdx = accumIdx / 2;
    uint shiftIdx = accumIdx % uint(2);
    uint shift = shiftIdx * 16;

    uint incr = 1 << shift;
    imageAtomicAdd(inTxPixelCounter[currIdx], ivec2(gl_FragCoord.xy), incr);
}

subroutine(AccumulatorFunc) void pctAccumulate() {
    ivec2 loc = ivec2(gl_FragCoord.xy);
    imageAtomicAdd(inTxPixelCounter[0], loc, 1);
#if numAccumTextures_<name> > 1
    if (accumIdx == 0) {
        imageAtomicAdd(inTxPixelCounter[1], loc, 1);
    }
#endif
}

subroutine(AccumulatorFunc) void densityAccumulate() {
    // NOTE: accumIdx should always be 0 in the density case
    imageAtomicAdd(inTxPixelCounter[0], ivec2(gl_FragCoord.xy), 1);
}

vec4 getFragColor(in vec4 originalColor) {
    // NOTE: originalColor allows implementing getFragColor as a passthrough for
    // complex fragment shaders like the procedural symbols, after they perform
    // color computation but before writing the final fragment color.
    accumulate();
    return vec4(0,0,0,0);
}

// END SCALE accumulatorScale_1stPass.frag
