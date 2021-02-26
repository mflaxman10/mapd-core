layout(r32ui) uniform coherent restrict uimage2D pixelCounter;

void main() {
  imageAtomicAdd(pixelCounter, ivec2(gl_FragCoord.xy), 1);
}
