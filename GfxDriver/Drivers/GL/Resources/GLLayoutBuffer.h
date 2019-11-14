#ifndef GFXDRIVER_GL_RESOURCES_GLLAYOUTBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLLAYOUTBUFFER_H_

#include "GfxDriver/Drivers/GL/Resources/GLBaseBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Resources/BufferLayout.h"

#include <boost/lambda/lambda.hpp>
#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/mem_fun.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index_container.hpp>

namespace GfxDriver {
namespace GL {

class GLLayoutManagerBuffer : public GLBaseBuffer {
 public:
  ~GLLayoutManagerBuffer() override {}

  uint64_t getNumUsedBytes(const BufferLayoutShPtr& layoutPtr = nullptr) const;
  uint32_t numItems(const BufferLayoutShPtr& layoutPtr = nullptr) const;
  uint64_t getOffsetBytes(const BufferLayoutShPtr& layoutPtr = nullptr) const;

  bool hasAttribute(const std::string& attrName,
                    const BufferLayoutShPtr& layoutPtr = nullptr) const;
  TypeGLSLShPtr getAttributeTypeGLSL(const std::string& attrName,
                                     const BufferLayoutShPtr& layoutPtr = nullptr) const;
  BufferAttrType getAttributeType(const std::string& attrName,
                                  const BufferLayoutShPtr& layoutPtr = nullptr) const;

  uint32_t getNumBufferLayouts() const { return _layoutMap.size(); }
  bool hasBufferLayout(const BufferLayoutShPtr& layoutPtr) const;
  bool hasBufferLayoutAtOffset(const uint64_t offsetBytes) const;
  void addBufferLayout(const BufferLayoutShPtr& layoutPtr,
                       const uint64_t numBytes,
                       const uint64_t offsetBytes = 0);
  void replaceBufferLayoutAtOffset(const BufferLayoutShPtr& newLayoutPtr,
                                   const uint64_t numBytes,
                                   const uint64_t offsetBytes);
  void deleteBufferLayoutAtOffset(const uint64_t offsetBytes);
  void deleteBufferLayout(const BufferLayoutShPtr& layoutPtr);
  void deleteAllBufferLayouts();

  const BufferLayoutShPtr getBufferLayoutAtIndex(const uint32_t idx) const;
  const BufferLayoutShPtr getBufferLayoutAtOffset(const uint64_t offsetBytes) const;

  using LayoutData = std::pair<uint64_t /*used_bytes*/, uint64_t /*offset_bytes*/>;
  LayoutData getBufferLayoutData(const BufferLayoutShPtr& layoutPtr) const;
  LayoutData getBufferLayoutDataAtIndex(const uint32_t idx) const;

#ifndef NDEBUG
  void debugPrintData(void* data, const BufferLayoutShPtr& layoutPtr, uint32_t idx);
#endif  // NDEBUG

 protected:
  explicit GLLayoutManagerBuffer(
      const DeviceContext& deviceCtx,
      ResourceType rsrcType,
      BufferType type,
      gl::GLenum target = gl::GL_ARRAY_BUFFER,
      gl::GLenum binding = gl::GL_ARRAY_BUFFER_BINDING,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic)
      : GLBaseBuffer(deviceCtx, rsrcType, type, target, binding, accessType, accessFreq) {
  }

  void makeEmpty() override {
    GLBaseBuffer::makeEmpty();
    deleteAllBufferLayouts();
  }

  struct BoundLayoutData {
    BufferLayoutShPtr layoutPtr;
    uint64_t usedBytes;
    uint64_t offsetBytes;

    BoundLayoutData() : layoutPtr(nullptr), usedBytes(0), offsetBytes(0) {}
    BoundLayoutData(const BufferLayoutShPtr& layout,
                    const uint64_t usedBytes,
                    const uint64_t offsetBytes)
        : layoutPtr(layout), usedBytes(usedBytes), offsetBytes(offsetBytes) {}
  };

  const BaseBufferLayout* _getBufferLayoutToUse(const BufferLayoutShPtr& layoutPtr,
                                                const std::string& errPrefix = "") const;

  const BoundLayoutData& _getBufferLayoutDataToUse(
      const BufferLayoutShPtr& layoutPtr,
      const std::string& errPrefix = "") const;

  const BoundLayoutData& _getBufferLayoutDataAtIndexToUse(const uint32_t idx) const;

  virtual void _validateBufferLayout(uint64_t numBytes,
                                     uint64_t offsetBytes,
                                     const BufferLayoutShPtr& layoutPtr,
                                     bool replaceExistingLayout = false,
                                     const std::string& errPrefix = "");
  void _updateBufferLayouts(const BufferLayoutShPtr& layoutPtr,
                            const uint64_t numBytes,
                            const uint64_t offsetBytes,
                            bool replaceExistingLayout = false);
  void _deleteBufferLayoutsExcept(const BufferLayoutShPtr& layout);
  void _deleteBufferLayout(const BufferLayoutShPtr& layout);

 private:
  virtual void _layoutUpdatedCB(const BoundLayoutData& preUpdateLayoutData,
                                const BoundLayoutData& postUpdateLayoutData) {}
  virtual void _layoutReplacedCB(const BoundLayoutData& replacedLayoutData,
                                 const BoundLayoutData& replacementLayoutData) {}
  virtual void _layoutDeletedCB(const BoundLayoutData& layoutData) {}
  virtual void _allLayoutsDeletedCB() {}

  struct BufferLayoutOffsetTag {};
  struct BufferLayoutTag {};
  typedef boost::multi_index_container<
      BoundLayoutData,
      boost::multi_index::indexed_by<
          boost::multi_index::ordered_unique<
              boost::multi_index::tag<BufferLayoutOffsetTag>,
              boost::multi_index::
                  member<BoundLayoutData, size_t, &BoundLayoutData::offsetBytes>>,
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<BufferLayoutTag>,
              boost::multi_index::member<BoundLayoutData,
                                         BufferLayoutShPtr,
                                         &BoundLayoutData::layoutPtr>>>>
      BufferLayoutMap;

  using BufferLayoutMapByOffset = BufferLayoutMap::index<BufferLayoutOffsetTag>::type;
  using BufferLayoutMapByPtr = BufferLayoutMap::index<BufferLayoutTag>::type;

  BufferLayoutMap _layoutMap;
};

template <typename LayoutType = BaseBufferLayout>
class GLLayoutBuffer : public GLLayoutManagerBuffer {
 public:
  ~GLLayoutBuffer() override {}

  const std::shared_ptr<LayoutType> getBufferLayoutAtIndex(const uint32_t idx) const {
    return _getLayoutSharedPointer(GLLayoutManagerBuffer::getBufferLayoutAtIndex(idx));
  }

  virtual void create(void* data,
                      const uint64_t numBytes,
                      const std::shared_ptr<LayoutType>& layoutPtr) {
    // TODO(croot): need to come up with a better error
    // resolution scheme here -- i.e. should we restore
    // the state of the layouts and memory on an error?
    // Or mark the vbo as undefined? Need to come up
    // with an appropriate scheme

    // Now do the actual buffering
    GLBaseBuffer::create(data, numBytes);

    _deleteBufferLayoutsExcept(layoutPtr != nullptr ? layoutPtr
                                                    : getBufferLayoutAtOffset(0));

    if (layoutPtr) {
      // add the layout, or update it if it is alread
      // bound to this vbo
      _updateBufferLayouts(layoutPtr, numBytes, 0);
    }
  }

  virtual void updateSubData(void* data,
                             const uint64_t numBytes,
                             const uint64_t offsetBytes,
                             const std::shared_ptr<LayoutType>& layoutPtr) {
    // TODO(croot): need to come up with a better error
    // resolution scheme here -- i.e. should we restore
    // the state of the layouts and memory on an error?
    // Or mark the vbo as undefined? Need to come up
    // with an appropriate scheme
    if (layoutPtr) {
      _validateBufferLayout(numBytes, offsetBytes, layoutPtr);
    }

    // now do the buffering
    GLBaseBuffer::updateSubData(data, numBytes, offsetBytes);

    if (layoutPtr) {
      _updateBufferLayouts(layoutPtr, numBytes, offsetBytes);
    }
  }

 protected:
  explicit GLLayoutBuffer(const DeviceContext& deviceCtx,
                          ResourceType rsrcType,
                          BufferType type,
                          gl::GLenum target = gl::GL_ARRAY_BUFFER,
                          gl::GLenum binding = gl::GL_ARRAY_BUFFER_BINDING,
                          BufferAccessType accessType = BufferAccessType::kHostVisible,
                          BufferAccessFreq accessFreq = BufferAccessFreq::kStatic)
      : GLLayoutManagerBuffer(deviceCtx,
                              rsrcType,
                              type,
                              target,
                              binding,
                              accessType,
                              accessFreq) {}

  const LayoutType* _getBufferLayoutToUse(const std::shared_ptr<LayoutType>& layoutPtr,
                                          const std::string& errPrefix = "") const {
    return _getLayoutPointer(
        GLLayoutManagerBuffer::_getBufferLayoutToUse(layoutPtr, errPrefix));
  }

 private:
  using GLLayoutManagerBuffer::create;
  using GLLayoutManagerBuffer::updateSubData;

  const std::shared_ptr<LayoutType> _getLayoutSharedPointer(
      const BufferLayoutShPtr& layout) const {
    auto rtn = std::dynamic_pointer_cast<LayoutType>(layout);
    return const_cast<const std::shared_ptr<LayoutType>&>(rtn);
  }

  std::shared_ptr<LayoutType> _getLayoutSharedPointer(BufferLayoutShPtr& layout) {
    return std::dynamic_pointer_cast<LayoutType>(layout);
  }

  const LayoutType* _getLayoutPointer(const BaseBufferLayout* layout) const {
    return dynamic_cast<const LayoutType*>(layout);
  }

  LayoutType* _getLayoutPointer(BaseBufferLayout* layout) {
    return dynamic_cast<LayoutType*>(layout);
  }
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLLAYOUTBUFFER_H_
