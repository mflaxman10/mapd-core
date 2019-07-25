#include "HitTestBuffers.h"
#include "GfxDriver/DeviceContext.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"
#include "QueryRenderer/RootCache.h"

namespace QueryRenderer {

namespace {
using ::GfxDriver::DeviceContext;
using Array2df = ::GfxDriver::Objects::Array2d<float>;

static Array2df create_gaussian_kernel(int kernelSize, float stddev = 1.0) {
  // NOTE: it is reasonable to create the gaussian kernel as a 2D
  // array for getIdAt() since we are only using the gaussian values
  // for sums and not as coefficients. If the latter, like in performing
  // a gaussian blur in image processing, then we'd want to take advantage
  // of the fact that the gaussian kernel is seperable:
  // See:
  // https://en.wikipedia.org/wiki/Gaussian_blur
  // and
  // https://en.wikipedia.org/wiki/Separable_filter
  assert(kernelSize > 0 && kernelSize % 2 == 1);

  Array2df kernel(kernelSize, kernelSize);

  std::unique_ptr<float[]> kernel1d(new float[kernelSize]);
  int i, j;
  float stddevsq2x = 2.0 * stddev * stddev;

  // NOTE: kernel size will always be odd
  int half_kernel_size = kernelSize / 2;
  for (i = -half_kernel_size, j = 0; i <= half_kernel_size; ++i, ++j) {
    kernel1d[j] =
        std::pow(M_E, -float(i * i) / stddevsq2x) / std::sqrt(M_PI * stddevsq2x);
  }

  for (i = 0; i < kernelSize; ++i) {
    for (j = 0; j < kernelSize; ++j) {
      kernel[i][j] = kernel1d[i] * kernel1d[j];
    }
  }

  return kernel;
}
}  // namespace

static bool id_counter_compare(const std::pair<unsigned int, float>& a,
                               const std::pair<unsigned int, float>& b) {
  return (a.second < b.second);
}

HitTestBuffers::HitTestBuffers(const QueryRendererContext& ctx)
    : ctx_(ctx), pbo_gpu_(GfxDriver::NullDeviceId), id_pixels_dirty_(false) {}
HitTestBuffers::~HitTestBuffers() {
  releasePbo();
}

HitInfo HitTestBuffers::getIdAt(uint32_t x, uint32_t y, uint32_t pixelRadius) {
  RUNTIME_EX_ASSERT(ctx_.doHitTest(),
                    "QueryRenderer " + std::string(ctx_.getRenderSession()) +
                        " was not initialized for hit-testing.");

  // try {
  uint64_t id = 0;
  int table_id = 0;

  if (id_1a_pixels_ && id_2_pixels_) {
    size_t width = ctx_.getWidth();
    size_t height = ctx_.getHeight();
    if (x < width && y < height) {
      // make sure we have fully updated our cached ids first before accessing
      updateCpuCache();

      if (pixelRadius == 0) {
        id = static_cast<uint64_t>(id_1a_pixels_->get(x, y));
        if (id_1b_pixels_) {
          id |= (static_cast<uint64_t>(id_1b_pixels_->get(x, y)) << 32);
        }
        table_id = id_2_pixels_->get(x, y);
      } else {
        using KernelMap = std::unordered_map<size_t, Array2df>;
        static KernelMap gaussKernels;

        size_t pixel_radius_2x_plus_1 = pixelRadius * 2 + 1;
        auto itr = gaussKernels.find(pixelRadius);
        if (itr == gaussKernels.end()) {
          itr = gaussKernels.insert(
              itr,
              std::make_pair(pixelRadius,
                             create_gaussian_kernel(pixel_radius_2x_plus_1, 0.75)));
        }

        const Array2df& kernel = itr->second;
        Array2dui ids_1a(pixel_radius_2x_plus_1, pixel_radius_2x_plus_1);
        Array2dui ids_1b(pixel_radius_2x_plus_1, pixel_radius_2x_plus_1);
        Array2di ids_2(pixel_radius_2x_plus_1, pixel_radius_2x_plus_1);

        ids_1a.copyFromPixelCenter(*id_1a_pixels_,
                                   x,
                                   y,
                                   pixelRadius,
                                   pixelRadius,
                                   pixelRadius,
                                   pixelRadius,
                                   ::GfxDriver::Objects::WrapType::USE_DEFAULT);

        if (id_1b_pixels_) {
          ids_1b.copyFromPixelCenter(*id_1b_pixels_,
                                     x,
                                     y,
                                     pixelRadius,
                                     pixelRadius,
                                     pixelRadius,
                                     pixelRadius,
                                     ::GfxDriver::Objects::WrapType::USE_DEFAULT);
        }

        ids_2.copyFromPixelCenter(*id_2_pixels_,
                                  x,
                                  y,
                                  pixelRadius,
                                  pixelRadius,
                                  pixelRadius,
                                  pixelRadius,
                                  ::GfxDriver::Objects::WrapType::USE_DEFAULT);

        // build up the counter
        std::unordered_map<unsigned int, std::unordered_map<uint64_t, float>>
            id_counter_map;
        decltype(id_counter_map)::iterator table_id_itr;
        std::unordered_map<uint64_t, float>::iterator id_itr;
        for (size_t i = 0; i < pixel_radius_2x_plus_1; ++i) {
          for (size_t j = 0; j < pixel_radius_2x_plus_1; ++j) {
            id = static_cast<uint64_t>(ids_1a[i][j]);
            id |= (static_cast<uint64_t>(ids_1b[i][j]) << 32);
            table_id = ids_2[i][j];

            // TODO(croot): what about cases where there's no table id defined?
            if (id > 0 &&
                kernel[i][j] >
                    0) {  // don't include empty pixels or gaussian distro outliers
              if ((table_id_itr = id_counter_map.find(table_id)) ==
                  id_counter_map.end()) {
                table_id_itr = id_counter_map.insert(
                    table_id_itr,
                    std::make_pair(table_id,
                                   std::unordered_map<uint64_t, float>({{id, 0.0}})));
              }

              if ((id_itr = table_id_itr->second.find(id)) ==
                  table_id_itr->second.end()) {
                id_itr = table_id_itr->second.insert(id_itr, std::make_pair(id, 0.0));
              }
              id_itr->second += kernel[i][j];
            }
          }
        }

        if (id_counter_map.size() == 0) {
          id = 0;
          table_id = 0;
        } else if (id_counter_map.size() == 1) {
          table_id_itr = id_counter_map.begin();
          if (table_id_itr->second.size() == 1) {
            id = table_id_itr->second.begin()->first;
          } else {
            id_itr = std::max_element(table_id_itr->second.begin(),
                                      table_id_itr->second.end(),
                                      id_counter_compare);
            id = id_itr->first;
          }
          table_id = table_id_itr->first;
        } else {
          std::vector<std::tuple<unsigned int, uint64_t, float>> flattened(
              id_counter_map.size());

          size_t idx = 0;
          std::for_each(id_counter_map.begin(),
                        id_counter_map.end(),
                        [&flattened, &idx](auto& item) {
                          auto itr = std::max_element(
                              item.second.begin(), item.second.end(), id_counter_compare);
                          flattened[idx++] =
                              std::make_tuple(item.first, itr->first, itr->second);
                        });

          auto itr = std::max_element(
              flattened.begin(), flattened.end(), [](auto& item, auto& item2) {
                return std::get<2>(item) < std::get<2>(item2);
              });
          id = std::get<1>(*itr);
          table_id = std::get<0>(*itr);
        }
      }
    }
  }

  auto rtnTableId = static_cast<TableId>((std::abs(table_id) >> 17) *
                                         (std::signbit(table_id) ? -1 : 1));
  auto dataId = static_cast<uint8_t>((std::abs(table_id) >> 12) & 31);
  auto nodeIdx = static_cast<int16_t>(std::abs(table_id) & 4095);
  return HitInfo(rtnTableId, id, dataId, nodeIdx);
  // } catch (...) {
  //   clear();

  //   std::rethrow_exception(std::current_exception());
  // }
}

void HitTestBuffers::updateFromFramebuffer(QueryFramebuffer& fbo) {
  auto const& device_context = fbo.getDeviceContext();
  // copy row/table id data over to the pbos for lazy device->host transfer
  CHECK(id_1a_pixels_ && id_2_pixels_ && pbo_1a_ && pbo_2_ &&
        device_context.getGpuId() == pbo_gpu_);
  DeviceContext::ContextGuard ctx_guard(&device_context, false);

  // Initiate async transfer via PBOs
  fbo.copyRowIdBufferToPbo(pbo_1a_, true);
  if (id_1b_pixels_ && pbo_1b_) {
    fbo.copyRowIdBufferToPbo(pbo_1b_, false);
  }
  fbo.copyTableIdBufferToPbo(pbo_2_);

  id_pixels_dirty_ = true;
}

void HitTestBuffers::createPbo(const std::set<GpuId>& usedGpus, int width, int height) {
  if (!usedGpus.empty() && (!pbo_1a_ || !pbo_1b_ || !pbo_2_)) {
    auto gpu_id = usedGpus.size() == 1 ? *usedGpus.begin()
                                       : ctx_.getRootGpuCache().getCompositorGpuId();
    auto const gpu_data = ctx_.getRootGpuCache().getGpuData(gpu_id);
    if (gpu_data) {
      DeviceContext::ContextGuard ctx_guard(&gpu_data->getDeviceContext(), false);

      auto width_to_use = (width < 0 ? ctx_.getWidth() : width);
      auto height_to_use = (height < 0 ? ctx_.getHeight() : height);
      pbo_1a_wk_ = gpu_data->getInactiveRowIdMapPbo(width_to_use, height_to_use);
      pbo_1a_ = pbo_1a_wk_.lock();
      pbo_1b_wk_ = gpu_data->getInactiveRowIdMapPbo(width_to_use, height_to_use);
      pbo_1b_ = pbo_1b_wk_.lock();
      pbo_2_wk_ = gpu_data->getInactiveTableIdMapPbo(width_to_use, height_to_use);
      pbo_2_ = pbo_2_wk_.lock();

      pbo_gpu_ = gpu_data->getGpuId();
    }
  }
}

void HitTestBuffers::releasePbo() {
  if (pbo_1a_ || pbo_1b_ || pbo_2_) {
    auto const gpu_data = ctx_.getRootGpuCache().getGpuData(pbo_gpu_);
    CHECK(gpu_data) << "Couldn't find gpu data for gpuid: " << pbo_gpu_
                    << ". Can't release pb";

    DeviceContext::ContextGuard ctx_guard(&gpu_data->getDeviceContext(), false);

    if (pbo_1a_) {
      pbo_1a_ = nullptr;
      gpu_data->setRowIdMapPboInactive(pbo_1a_wk_);
    }

    if (pbo_1b_) {
      pbo_1b_ = nullptr;
      gpu_data->setRowIdMapPboInactive(pbo_1b_wk_);
    }

    if (pbo_2_) {
      pbo_2_ = nullptr;
      gpu_data->setTableIdMapPboInactive(pbo_2_wk_);
    }

    pbo_gpu_ = GfxDriver::NullDeviceId;
  }
}

void HitTestBuffers::validatePbo() {
  if (pbo_1a_ || pbo_1b_ || pbo_2_) {
    auto gpu_ids = ctx_.getUsedGpus();

    bool is_valid = (gpu_ids.size() && (pbo_gpu_ == *gpu_ids.begin()));
    if (is_valid && gpu_ids.size() > 1) {
      auto const& global_context = ctx_.getRootGpuCache();
      auto const gpu_data = global_context.getGpuData(pbo_gpu_);
      CHECK(gpu_data);
      if (global_context.getCompositorGpuId() != pbo_gpu_) {
        is_valid = false;
      }
    }

    if (!is_valid) {
      releasePbo();
    }
  }
}

bool HitTestBuffers::updateCpuCache() {
  if (id_1a_pixels_ && id_2_pixels_) {
    if (id_pixels_dirty_) {
      size_t width = ctx_.getWidth();
      size_t height = ctx_.getHeight();
      CHECK(id_1a_pixels_->getWidth() == width && id_1a_pixels_->getHeight() == height &&
            id_2_pixels_->getWidth() == width && id_2_pixels_->getHeight() == height);

      unsigned int* raw_ids_1a = id_1a_pixels_->getDataPtr();
      int* raw_ids_2 = id_2_pixels_->getDataPtr();

      auto const gpu_data = ctx_.getRootGpuCache().getGpuData(pbo_gpu_);
      if (gpu_data) {
        DeviceContext::ContextGuard ctx_guard(&gpu_data->getDeviceContext(), true);
        pbo_1a_->readIdBuffer(width, height, raw_ids_1a);
        if (id_1b_pixels_ && pbo_1b_) {
          auto raw_ids_1b = id_1b_pixels_->getDataPtr();
          pbo_1b_->readIdBuffer(width, height, raw_ids_1b);
        }
        pbo_2_->readIdBuffer(width, height, raw_ids_2);
        releasePbo();
      }

      id_pixels_dirty_ = false;
    }
    return true;
  }
  return false;
}

void HitTestBuffers::resize(uint32_t width, uint32_t height) {
  // resize the cpu-bound pixels that store the ids per-pixel
  if (!id_1a_pixels_) {
    id_1a_pixels_ = std::make_unique<Array2dui>(width, height);
  } else {
    id_1a_pixels_->resize(width, height);
  }

  if (!id_1b_pixels_) {
    id_1b_pixels_ = std::make_unique<Array2dui>(width, height);
  } else {
    id_1b_pixels_->resize(width, height);
  }

  if (!id_2_pixels_) {
    id_2_pixels_ = std::make_unique<Array2di>(width, height);
  } else {
    id_2_pixels_->resize(width, height);
  }

  if (pbo_1a_) {
    CHECK(pbo_2_);
    auto gpu_data = ctx_.getRootGpuCache().getGpuData(pbo_gpu_);
    CHECK(gpu_data);

    DeviceContext::ContextGuard ctx_guard(&gpu_data->getDeviceContext(), false);
    pbo_1a_->resize(width, height);
    if (pbo_1b_) {
      pbo_1b_->resize(width, height);
    }
    pbo_2_->resize(width, height);
  }
}

void HitTestBuffers::resetCpuCache() {
  if (id_1a_pixels_) {
    id_1a_pixels_->resetToDefault();
  }
  if (id_1b_pixels_) {
    id_1b_pixels_->resetToDefault();
  }
  if (id_2_pixels_) {
    id_2_pixels_->resetToDefault();
  }
}

}  // namespace QueryRenderer
