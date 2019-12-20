#include "GfxDriver/Drivers/GL/Resources/GLBlockBuffer.h"
#include "GfxDriver/DeviceContext.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

static uint64_t calcNumBytesPerItem(uint64_t bytesInBlock,
                                    uint64_t alignmentBytes,
                                    uint32_t numItems) {
  if (numItems > 1) {
    uint64_t mod = bytesInBlock % alignmentBytes;

    if (!mod) {
      return bytesInBlock;
    } else {
      return bytesInBlock + alignmentBytes - mod;
    }
  }

  return numItems * alignmentBytes;
}

GLBlockBuffer::GLBlockBuffer(const DeviceContext& deviceCtx,
                             ResourceType rsrcType,
                             BufferType type,
                             gl::GLenum target,
                             gl::GLenum binding,
                             BufferAccessType accessType,
                             BufferAccessFreq accessFreq)
    : GLLayoutBuffer(deviceCtx, rsrcType, type, target, binding, accessType, accessFreq) {
}

GLBlockBuffer::GLBlockBuffer(const DeviceContext& deviceCtx,
                             ResourceType rsrcType,
                             BufferType type,
                             gl::GLenum target,
                             gl::GLenum binding,
                             uint64_t numBytes,
                             BufferAccessType accessType,
                             BufferAccessFreq accessFreq)
    : GLBlockBuffer(deviceCtx, rsrcType, type, target, binding, accessType, accessFreq) {
  if (type == BufferType::kUniformBuffer) {
    // only do this for UBOs
    uint64_t alignBytes = getDeviceContext().getLimits().uniform_buffer_alignment;
    uint64_t mod = numBytes % alignBytes;
    if (mod > 0) {
      // TODO(croot): should I just throw a runtime error instead?
      int64_t diff = numBytes + alignBytes - mod;
      LOG(WARNING) << "Trying to allocate a uniform buffer with " +
                          std::to_string(numBytes) +
                          " bytes, but it does not alignment requirement of " +
                          std::to_string(alignBytes) + " bytes (" +
                          std::to_string(numBytes) + "/" + std::to_string(alignBytes) +
                          " != 0). Increasing the allocation to " + std::to_string(diff) +
                          " bytes to meet that requirement";
      numBytes = diff;
    }
  }
  GLBaseBuffer::create(nullptr, numBytes);
}

GLBlockBuffer::~GLBlockBuffer() {
  cleanupResource();
}

uint64_t GLBlockBuffer::getNumBytesInBlock(
    const ShaderBlockLayoutShPtr& layoutPtr) const {
  auto base_buffer_layout_rawptr = getLayoutManager().getBufferLayoutToUse(
      layoutPtr, "Cannot get number of bytes in uniform buffer block. ");
  auto shader_block_layout_rawptr =
      dynamic_cast<const ShaderBlockLayout*>(base_buffer_layout_rawptr);
  return (shader_block_layout_rawptr ? shader_block_layout_rawptr->getNumBytesInBlock()
                                     : 0);
}

uint64_t GLBlockBuffer::getNumBytesPerItem(
    const ShaderBlockLayoutShPtr& layoutPtr) const {
  return getNumBytes() / getLayoutManager().numItems(layoutPtr);
}

void GLBlockBuffer::create(const void* data,
                           const uint64_t numBytes,
                           const BufferLayoutShPtr& layoutPtr) {
  auto fullNumBytesToUse = numBytes;
  std::unique_ptr<uint8_t[]> newData = nullptr;

  auto shader_block_layout = std::dynamic_pointer_cast<ShaderBlockLayout>(layoutPtr);

  if (shader_block_layout) {
    auto numBytesPerItem = shader_block_layout->getNumBytesInBlock();
    RUNTIME_EX_ASSERT(
        numBytes % numBytesPerItem == 0,
        "Cannot allocate " + std::to_string(numBytesPerItem) +
            " bytes of data for uniform buffer. It does not align with the " +
            std::to_string(numBytesPerItem) +
            " bytes required by the shader block layout.");

    if (data && numBytesPerItem % shader_block_layout->getNumBytesPerItem() != 0) {
      auto numItems = numBytes / shader_block_layout->getNumBytesInBlock();

      auto numBytesToUse = calcNumBytesPerItem(shader_block_layout->getNumBytesInBlock(),
                                               shader_block_layout->getNumBytesPerItem(),
                                               numItems);

      fullNumBytesToUse = numBytesToUse * numItems;
      newData.reset(new uint8_t[fullNumBytesToUse]);
      const uint8_t* oldRawData = reinterpret_cast<const uint8_t*>(data);
      uint8_t* newRawData = newData.get();
      std::fill(&newRawData[0], &newRawData[fullNumBytesToUse], 0);

      for (uint64_t i = 0; i < numItems; ++i) {
        std::copy(&oldRawData[i * numBytesPerItem],
                  &oldRawData[(i + 1) * numBytesPerItem],
                  &newRawData[i * numBytesToUse]);
      }

      data = newRawData;
    }
  }

  GLLayoutBuffer::create(data, fullNumBytesToUse, layoutPtr);
}

}  // namespace GL
}  // namespace GfxDriver
