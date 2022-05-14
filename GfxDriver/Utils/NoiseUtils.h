#pragma once

namespace gfx {

// Standard fractal noise function using simplex noise as the basis
float fractal_noise(int iterations,
                    float x,
                    float y,
                    float scale,
                    float persistence = 0.5f,
                    float low = 0.0f,
                    float high = 1.0f);

}  // namespace gfx
