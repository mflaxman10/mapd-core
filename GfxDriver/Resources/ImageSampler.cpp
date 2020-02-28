#include "GfxDriver/Resources/ImageSampler.h"

#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"

namespace gfx {

ImageSampler::ImageSampler(const Texture2d& image)
    : Resource(image.getDeviceContext(), ResourceType::kImageSampler)
    , texture_sampler_state_(image.getSamplerState()) {}

ImageSampler::ImageSampler(const Texture2dArray& image_array)
    : Resource(image_array.getDeviceContext(), ResourceType::kImageSampler)
    , texture_sampler_state_(image_array.getSamplerState()) {}

}  // namespace gfx
