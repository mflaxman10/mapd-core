#include <glm/gtc/noise.hpp>

namespace gfx {

// Standard fractal noise function using simplex noise as the basis
float fractal_noise(int iterations,
                    float x,
                    float y,
                    float scale,
                    float persistence = 0.5f,
                    float low = 0.0f,
                    float high = 1.0f) {
  float max_amplitude = 0.f;
  float amplitude = 1.0f;
  float frequency = scale;
  float noise = 0.f;

  for (int i = 0; i < iterations; ++i) {
    noise += glm::simplex<float>(glm::vec2(x * frequency, y * frequency)) * amplitude;
    max_amplitude += amplitude;
    amplitude *= persistence;
    frequency *= 2.0f;
  }

  noise /= max_amplitude;
  noise = noise * (high - low) * 0.5f + (high + low) * 0.5f;

  return noise;
}

}  // namespace gfx
