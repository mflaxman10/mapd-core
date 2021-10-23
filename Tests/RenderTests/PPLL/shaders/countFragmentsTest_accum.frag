layout(r32ui) uniform restrict uimage2D fragmentCount;

void main(void)
{
  imageAtomicAdd(fragmentCount, ivec2(gl_FragCoord.xy), 1);
}
