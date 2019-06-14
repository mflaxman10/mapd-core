#ifndef GFXDRIVER_GL_RESOURCES_GLBUFFERLAYOUT_H_
#define GFXDRIVER_GL_RESOURCES_GLBUFFERLAYOUT_H_

#include "Enums.h"
#include "Types.h"

#include "../../../RenderError.h"
#include "../TypeGL.h"
#include "../Types.h"

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index_container.hpp>

#include <array>

namespace GfxDriver {
namespace GL {

struct GLBufferAttrInfo {
  std::string name;
  BufferAttrType type;
  BaseTypeGL* typeInfo;
  uint64_t stride;
  uint64_t offset;

  GLBufferAttrInfo(const GLBufferAttrInfo& other)
      : name(other.name)
      , type(other.type)
      , typeInfo(other.typeInfo)
      , stride(other.stride)
      , offset(other.offset) {}
  GLBufferAttrInfo(const std::string& name,
                   BufferAttrType type,
                   BaseTypeGL* typeInfo,
                   uint64_t stride,
                   uint64_t offset)
      : name(name), type(type), typeInfo(typeInfo), stride(stride), offset(offset) {}

  bool operator==(const GLBufferAttrInfo& attrInfo) const {
    return (type == attrInfo.type && stride == attrInfo.stride &&
            offset == attrInfo.offset);
  }

  bool operator!=(const GLBufferAttrInfo& attrInfo) const {
    return !operator==(attrInfo);
  }
};

class GLBaseBufferLayout {
 public:
  GLBaseBufferLayout(const GLBaseBufferLayout& layout);
  GLBaseBufferLayout(BufferLayoutType layoutType);
  virtual ~GLBaseBufferLayout() {}

  static void initializeAttributeTypes();

  BufferLayoutType getLayoutType() const { return _layoutType; }
  virtual uint64_t getNumBytesPerItem() const { return _itemByteSize; }

  bool hasAttribute(const std::string& attrName) const;

  TypeGLShPtr getAttributeTypeGL(const std::string& attrName) const;

  BufferAttrType getAttributeType(const std::string& attrName) const;

  const GLBufferAttrInfo& getAttributeInfo(const std::string& attrName) const;
  int getAttributeByteOffset(const std::string& attrName) const;

  // TODO(croot): add an iterator to iterate over the attributes?
  inline int numAttributes() const { return _attrMap.size(); }
  const GLBufferAttrInfo& operator[](const uint32_t i) const;

  virtual bool operator==(const GLBaseBufferLayout& layoutPtr) const;
  virtual bool operator!=(const GLBaseBufferLayout& layoutPtr) const {
    return !operator==(layoutPtr);
  }

 protected:
  // tags for boost::multi_index_container
  struct name {};
  struct rsrcid {};

  typedef boost::multi_index_container<
      GLBufferAttrInfo,
      boost::multi_index::indexed_by<
          boost::multi_index::random_access<>,

          // hashed on name
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<name>,
              boost::multi_index::
                  member<GLBufferAttrInfo, std::string, &GLBufferAttrInfo::name>>>>
      BufferAttrMap;

  using BufferAttrMap_by_name = BufferAttrMap::index<name>::type;

  BufferLayoutType _layoutType;
  BufferAttrMap _attrMap;

  uint64_t _itemByteSize;

  static std::array<TypeGLUqPtr, static_cast<uint32_t>(BufferAttrType::kCOUNT)>
      attrTypeInfo;
  static BufferAttrType getBufferAttrType(const uint32_t a,
                                          const uint32_t numComponents = 1);
  static BufferAttrType getBufferAttrType(const int32_t a,
                                          const uint32_t numComponents = 1);
  static BufferAttrType getBufferAttrType(const float a,
                                          const uint32_t numComponents = 1);
  static BufferAttrType getBufferAttrType(const double a,
                                          const uint32_t numComponents = 1);
  static BufferAttrType getBufferAttrType(const uint64_t a,
                                          const uint32_t numComponents = 1);
  static BufferAttrType getBufferAttrType(const int64_t a,
                                          const uint32_t numComponents = 1);

 private:
  virtual void bindToShader(GLShader* activeShader,
                            const uint64_t usedBytes,
                            const uint64_t offsetBytes,
                            const std::string& attr = "",
                            const std::string& shaderAttr = "",
                            const uint32_t numInstancesForAttr = 0) const = 0;

  friend class ::GfxDriver::GL::GLLayoutManagerBuffer;
  friend class ::GfxDriver::GL::GLVertexBuffer;
};

class GLCustomBufferLayout : public GLBaseBufferLayout {
 public:
  GLCustomBufferLayout(const GLCustomBufferLayout& layout) : GLBaseBufferLayout(layout) {}
  GLCustomBufferLayout() : GLBaseBufferLayout(BufferLayoutType::kCustom) {}
  ~GLCustomBufferLayout() override {}

  void addAttribute(const std::string& attrName,
                    BufferAttrType type,
                    uint64_t stride,
                    uint64_t offset);

 private:
  void bindToShader(GLShader* activeShader,
                    const uint64_t usedBytes,
                    const uint64_t offsetBytes,
                    const std::string& attr = "",
                    const std::string& shaderAttr = "",
                    const uint32_t numInstancesForAttr = 0) const final {
    // TODO(croot): implement
    THROW_RUNTIME_EX("CustomBufferLayout::bindToShader() has yet to be implemented.");
  }
};

class GLInterleavedBufferLayout : public GLBaseBufferLayout {
 public:
  GLInterleavedBufferLayout(const GLInterleavedBufferLayout& layout)
      : GLBaseBufferLayout(layout) {}
  GLInterleavedBufferLayout() : GLBaseBufferLayout(BufferLayoutType::kInterleaved) {}

  void addAttribute(const std::string& attrName, const BufferAttrType type);

  template <typename T, uint32_t numComponents = 1>
  void addAttribute(const std::string& attrName) {
    RUNTIME_EX_ASSERT(!hasAttribute(attrName) && attrName.length(),
                      "GLInterleavedBufferLayout::addAttribute(): attribute " + attrName +
                          " already exists in the layout.");

    BufferAttrType type = getBufferAttrType(T(0), numComponents);
    int enumVal = static_cast<int>(type);

    _attrMap.emplace_back(attrName, type, attrTypeInfo[enumVal].get(), -1, _itemByteSize);

    _itemByteSize += attrTypeInfo[enumVal]->numBytes();
  }

 private:
  void bindToShader(GLShader* activeShader,
                    const uint64_t usedBytes,
                    const uint64_t offsetBytes,
                    const std::string& attr = "",
                    const std::string& shaderAttr = "",
                    const uint32_t numInstancesForAttr = 0) const final;
};

class GLSequentialBufferLayout : public GLBaseBufferLayout {
 public:
  GLSequentialBufferLayout(const GLSequentialBufferLayout& layout)
      : GLBaseBufferLayout(layout) {}
  GLSequentialBufferLayout() : GLBaseBufferLayout(BufferLayoutType::kSequential) {}

  void addAttribute(const std::string& attrName, BufferAttrType type);

  template <typename T, int numComponents = 1>
  void addAttribute(const std::string& attrName) {
    RUNTIME_EX_ASSERT(!hasAttribute(attrName) && attrName.length(),
                      "GLSequentialBufferLayout::addAttribute(): attribute " + attrName +
                          " already exists in the layout.");

    BufferAttrType type = getBufferAttrType(T(0), numComponents);
    int enumVal = static_cast<int>(type);
    _attrMap.emplace_back(attrName,
                          type,
                          attrTypeInfo[enumVal].get(),
                          attrTypeInfo[enumVal]->numBytes(),
                          -1);

    _itemByteSize += attrTypeInfo[enumVal]->numBytes();
  }

 private:
  void bindToShader(GLShader* activeShader,
                    const uint64_t usedBytes,
                    const uint64_t offsetBytes,
                    const std::string& attr = "",
                    const std::string& shaderAttr = "",
                    const uint32_t numInstancesForAttr = 0) const final;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLBUFFERLAYOUT_H_
