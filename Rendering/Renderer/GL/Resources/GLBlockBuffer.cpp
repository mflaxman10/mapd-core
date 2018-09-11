#include "GLBlockBuffer.h"

using namespace gl;

namespace Rendering {
namespace GL {
namespace Resources {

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

GLBlockBuffer::GLBlockBuffer(const RendererWkPtr& rendererPtr,
                             GLResourceType rsrcType,
                             GLBufferType type,
                             gl::GLenum target,
                             gl::GLenum binding,
                             BufferAccessType accessType,
                             BufferAccessFreq accessFreq)
    : GLLayoutBuffer<GLShaderBlockLayout>(rendererPtr,
                                          rsrcType,
                                          type,
                                          target,
                                          binding,
                                          accessType,
                                          accessFreq) {}

GLBlockBuffer::GLBlockBuffer(const RendererWkPtr& rendererPtr,
                             GLResourceType rsrcType,
                             GLBufferType type,
                             gl::GLenum target,
                             gl::GLenum binding,
                             uint64_t numBytes,
                             BufferAccessType accessType,
                             BufferAccessFreq accessFreq)
    : GLBlockBuffer(rendererPtr,
                    rsrcType,
                    type,
                    target,
                    binding,
                    accessType,
                    accessFreq) {
  if (type == GLBufferType::UNIFORM_BUFFER) {
    // only do this for UBOs
    uint64_t alignBytes = getNumAlignmentBytes();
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

void GLBlockBuffer::_makeEmpty() {
  GLLayoutBuffer<GLShaderBlockLayout>::_makeEmpty();
}

void GLBlockBuffer::_validateBufferLayout(uint64_t numBytes,
                                          uint64_t offsetBytes,
                                          const GLBufferLayoutShPtr& layoutPtr,
                                          bool replaceExistingLayout,
                                          const std::string& errPrefix) {
  GLLayoutManagerBuffer::_validateBufferLayout(
      numBytes, offsetBytes, layoutPtr, replaceExistingLayout, errPrefix);

  auto sblayoutPtr = std::dynamic_pointer_cast<GLShaderBlockLayout>(layoutPtr);
  RUNTIME_EX_ASSERT(
      sblayoutPtr, "GLBlockBuffers only support GLShaderBlockLayout. Validation failed.");
}

uint64_t GLBlockBuffer::getNumBytesInBlock(
    const GLShaderBlockLayoutShPtr& layoutPtr) const {
  auto layout = _getBufferLayoutToUse(
      layoutPtr, "Cannot get number of bytes in uniform buffer block. ");
  return (layout ? layout->getNumBytesInBlock() : 0);
}

uint64_t GLBlockBuffer::getNumBytesPerItem(
    const GLShaderBlockLayoutShPtr& layoutPtr) const {
  return getNumBytes() / numItems(layoutPtr);
}

uint64_t GLBlockBuffer::getNumAlignmentBytes() const {
  GLBufferType type = getType();
  if (type == GLBufferType::SHADER_STORAGE_BUFFER) {
    return GLShaderBlockLayout::getShaderStorageBufferAlignmentBytes();
  } else if (type == GLBufferType::UNIFORM_BUFFER) {
    return GLShaderBlockLayout::getUniformBufferAlignmentBytes();
  }
  CHECK(false) << "Unsupported GLBufferType!";
  return size_t(0);
}

void GLBlockBuffer::create(void* data,
                           const uint64_t numBytes,
                           const GLShaderBlockLayoutShPtr& layoutPtr) {
  auto fullNumBytesToUse = numBytes;
  std::unique_ptr<uint8_t[]> newData = nullptr;

  if (layoutPtr) {
    auto numBytesPerItem = layoutPtr->getNumBytesInBlock();
    RUNTIME_EX_ASSERT(
        numBytes % numBytesPerItem == 0,
        "Cannot allocate " + std::to_string(numBytesPerItem) +
            " bytes of data for uniform buffer. It does not align with the " +
            std::to_string(numBytesPerItem) +
            " bytes required by the shader block layout.");

    if (data && numBytesPerItem % layoutPtr->getNumBytesPerItem() != 0) {
      auto numItems = numBytes / layoutPtr->getNumBytesInBlock();

      auto numBytesToUse = calcNumBytesPerItem(
          layoutPtr->getNumBytesInBlock(), layoutPtr->getNumBytesPerItem(), numItems);

      fullNumBytesToUse = numBytesToUse * numItems;
      newData.reset(new uint8_t[fullNumBytesToUse]);
      uint8_t* oldRawData = reinterpret_cast<uint8_t*>(data);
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

  GLLayoutBuffer<GLShaderBlockLayout>::create(data, fullNumBytesToUse, layoutPtr);
}

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering
