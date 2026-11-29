/*
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <atomic>
#include <numeric>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "CudaMgr/CudaMgr.h"
#include "TestHelpers.h"

extern size_t g_jump_buffer_size;
extern size_t g_jump_buffer_min_h2d_transfer_threshold;
extern size_t g_jump_buffer_min_d2h_transfer_threshold;

class DataTransferTest : public testing::Test {
 protected:
  void SetUp() override {
    g_jump_buffer_min_h2d_transfer_threshold = 0;
    g_jump_buffer_min_d2h_transfer_threshold = 0;

    host_buffer_ = std::vector<int8_t>(num_allocated_bytes_);
    std::iota(host_buffer_.begin(), host_buffer_.end(), 1);
  }

  void TearDown() override { cuda_mgr_->freeDeviceMem(device_buffer_); }

  void copyDataToDeviceAndBackAndAssertExpectedContent() {
    cuda_mgr_ = std::make_unique<CudaMgr_Namespace::CudaMgr>(1);
    device_buffer_ = cuda_mgr_->allocateDeviceMem(num_allocated_bytes_, 0);
    cuda_mgr_->copyHostToDevice(device_buffer_,
                                host_buffer_.data(),
                                num_transfer_bytes_,
                                test_device_id_,
                                "CudaMgrTest",
                                cuda_stream_);

    std::vector<int8_t> smaller_host_buffer(num_transfer_bytes_);
    cuda_mgr_->copyDeviceToHost(smaller_host_buffer.data(),
                                device_buffer_,
                                num_transfer_bytes_,
                                "CudaMgrTest",
                                cuda_stream_);

    EXPECT_EQ(smaller_host_buffer,
              std::vector<int8_t>(host_buffer_.begin(),
                                  host_buffer_.begin() + num_transfer_bytes_));
  }

  std::vector<int8_t> host_buffer_;
  int8_t* device_buffer_;
  std::unique_ptr<CudaMgr_Namespace::CudaMgr> cuda_mgr_;

  static constexpr size_t num_allocated_bytes_{100};
  static constexpr size_t num_transfer_bytes_{10};
  static constexpr CUstream cuda_stream_{0};
  static constexpr int32_t test_device_id_{0};
};

TEST_F(DataTransferTest, WithoutJumpBuffers) {
  g_jump_buffer_size = 0;
  copyDataToDeviceAndBackAndAssertExpectedContent();
}

TEST_F(DataTransferTest, WithJumpBuffers) {
  g_jump_buffer_size = 5;
  copyDataToDeviceAndBackAndAssertExpectedContent();
}

// Regression test for a producer/consumer race in JumpBufferTransferMgr:
// segment_buffer_size was a single variable shared by both ping-pong
// segments. If the producer finished filling segment i+1 before the
// consumer read the size for segment i, the consumer copied the wrong
// byte count - every byte after that boundary landed shifted in the
// destination buffer and the tail kept stale heap content.
//
// Sizes below are chosen so the last segment differs in size from the
// rest, making a raced size read observable: odd byte counts produce two
// segments differing by one byte; the >2-segment case leaves a large
// tail shift. Spinning noise threads widen the consumer-stall window so
// the buggy interleaving is reached with high probability.
class JumpBufferStressTest : public testing::Test {
 protected:
  static constexpr size_t jump_buffer_bytes{64ULL * 1024 * 1024};
  static constexpr size_t max_transfer_bytes{70ULL * 1024 * 1024};

  void SetUp() override {
    g_jump_buffer_size = jump_buffer_bytes;
    g_jump_buffer_min_h2d_transfer_threshold = 0;
    g_jump_buffer_min_d2h_transfer_threshold = 0;
    cuda_mgr_ = std::make_unique<CudaMgr_Namespace::CudaMgr>(1);
    device_buffer_ = cuda_mgr_->allocateDeviceMem(max_transfer_bytes, 0);
  }

  void TearDown() override {
    cuda_mgr_->freeDeviceMem(device_buffer_);
    g_jump_buffer_size = 128ULL * 1024 * 1024;
  }

  void roundTrip(const size_t num_bytes, const int iters) {
    const auto spinners = static_cast<unsigned>(
        std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 1));
    std::atomic<bool> stop{false};
    std::vector<std::thread> noise;
    for (unsigned i = 0; i < spinners; ++i) {
      noise.emplace_back([&stop] {
        while (!stop.load(std::memory_order_relaxed)) {
        }
      });
    }
    std::vector<int8_t> src(num_bytes);
    std::vector<int8_t> dst(num_bytes);
    for (int iter = 0; iter < iters; ++iter) {
      for (size_t i = 0; i < num_bytes; ++i) {
        src[i] = static_cast<int8_t>((i + iter) & 0x7f);
      }
      std::fill(dst.begin(), dst.end(), int8_t{0});
      cuda_mgr_->copyHostToDevice(device_buffer_,
                                  src.data(),
                                  num_bytes,
                                  0,
                                  "JumpBufferStressTest",
                                  /*cuda_stream=*/0);
      cuda_mgr_->copyDeviceToHost(dst.data(),
                                  device_buffer_,
                                  num_bytes,
                                  "JumpBufferStressTest",
                                  /*cuda_stream=*/0);
      ASSERT_EQ(src, dst) << "round-trip mismatch, num_bytes=" << num_bytes
                          << " iter=" << iter;
    }
    stop.store(true);
    for (auto& t : noise) {
      t.join();
    }
  }

  std::unique_ptr<CudaMgr_Namespace::CudaMgr> cuda_mgr_;
  int8_t* device_buffer_{nullptr};
};

// Two segments whose sizes differ by one byte (odd transfer size). A
// raced read copies segment_size-1 bytes for segment 0 and shifts the
// entire second half of the payload by one byte.
TEST_F(JumpBufferStressTest, OddSizeTwoSegments) {
  roundTrip(/*num_bytes=*/jump_buffer_bytes + 1, /*iters=*/10);
}

// Three segments with a small remainder: seg_size, seg_size, remainder.
TEST_F(JumpBufferStressTest, ThreeSegmentsSmallRemainder) {
  roundTrip(/*num_bytes=*/2 * (jump_buffer_bytes / 2) + 1024 * 1024 + 3,
            /*iters=*/10);
}

// Byte counts exactly on and just past the thresholds and boundaries.
TEST_F(JumpBufferStressTest, BoundarySizes) {
  for (const size_t num_bytes :
       {jump_buffer_bytes / 2,
        jump_buffer_bytes / 2 + 1,
        jump_buffer_bytes - 1,
        jump_buffer_bytes + 1024 * 1024 - 1}) {
    roundTrip(num_bytes, /*iters=*/5);
  }
}

int main(int argc, char** argv) {
  TestHelpers::init_logger_stderr_only(argc, argv);
  testing::InitGoogleTest(&argc, argv);

  int err{0};
  try {
    err = RUN_ALL_TESTS();
  } catch (const std::exception& e) {
    LOG(ERROR) << e.what();
  }

  return err;
}
