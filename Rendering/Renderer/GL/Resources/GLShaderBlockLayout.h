#ifndef RENDERING_GL_RESOURCES_GLSHADERBLOCKLAYOUT_H_
#define RENDERING_GL_RESOURCES_GLSHADERBLOCKLAYOUT_H_

#include "Enums.h"
#include "GLBufferLayout.h"
#include "GLShader.h"

namespace Rendering {
namespace GL {
namespace Resources {

class GLShaderBlockLayout : public GLBaseBufferLayout {
 public:
  GLShaderBlockLayout(GLBufferType bufferType, ShaderBlockLayoutType layoutType);
  ~GLShaderBlockLayout();

  bool operator==(const GLShaderBlockLayout& layout) const;
  bool operator!=(const GLShaderBlockLayout& layout) const;

  ShaderBlockLayoutType getLayoutType() const { return _layoutType; }
  uint64_t getNumBytesInBlock() const {
    CHECK(!_addingAttrs) << "Please call the endAddingAttrs() method before calling "
                            "methods requiring the all attributes to be added.";
    return _itemByteSize;
  }

  uint64_t getNumBytesPerItem() const final {
    return _itemByteSize;
  }  // instead of SSBO alignment

  void beginAddingAttrs();
  void endAddingAttrs();

  template <typename T, int numComponents = 1>
  void addAttribute(const std::string& attrName) {
    CHECK(_addingAttrs)
        << "Please call the \"beginAddingAttrs()\" method before adding attributes.";
    RUNTIME_EX_ASSERT(_layoutType == ShaderBlockLayoutType::STD140 ||
                          _layoutType == ShaderBlockLayoutType::STD430,
                      "Cannot add attribute " + attrName +
                          ". Attributes can only be added to a std140 or std430 shader "
                          "block layout via this public interface.");

    RUNTIME_EX_ASSERT(!hasAttribute(attrName) && attrName.length(),
                      "GLShaderBlockLayout::addAttribute(): attribute " + attrName +
                          " already exists in the layout.");

    GLBufferAttrType type = getBufferAttrType(T(0), numComponents);
    int enumVal = static_cast<int>(type);
    BaseTypeGL* typeGL = attrTypeInfo[enumVal].get();

    // TODO(croot): there's a lot to do to make this fully functional,
    // i.e. supporting matrices and structs, and arrays of all types
    // Starting with the basics.

    int dataSz = sizeof(T);
    const auto offset = _addDataFromSizeInternal(dataSz, numComponents);

    _attrMap.emplace_back(attrName, type, typeGL, -1, _itemByteSize);
    _itemByteSize += offset;
  }

  void addAttribute(const std::string& attrName, const GLBufferAttrType type);

  // TODO(croot): what about other shader block options (i.e. bindings/locations, matrix
  // storage order, etc.)
  std::string buildShaderBlockCode(
      const std::string& blockName,
      const std::string& instanceName = "",
      StorageQualifier storageQualifier = StorageQualifier::IN);

  static uint64_t getUniformBufferAlignmentBytes();
  static uint64_t getShaderStorageBufferAlignmentBytes();

 private:
  GLShaderBlockLayout(GLBufferType bufferType,
                      ShaderBlockLayoutType layoutType,
                      const GLShaderShPtr& shaderPtr,
                      uint64_t blockByteSize);

  // TODO(croot): if these values can vary per-gpu, then we probably
  // need to store these on a per-object basis or query directly from
  // the context when needed. But if these are defined per driver, then
  // keeping them static is fine.
  // TODO(scb): add these to a Device::QueryLimits function during Renderer->Device
  // refactor pass. Also, reconcile the sizes (they should probably all be 64-bit values,
  // but since we lazy init these and I don't want to change that in this pass I'm just
  // deferring for now.)
  static int32_t uniformBufferOffsetAlignment;
  static int32_t maxUniformBlockSize;
  static int32_t shaderStorageBufferOffsetAlignment;
  static int32_t maxShaderStorageBlockSize;

  uint64_t _addDataFromSizeInternal(const uint64_t datasz, const uint32_t numcomponents);

  template <typename T, int numComponents = 1>
  void addAttribute(const std::string& attrName, gl::GLuint attrIdx) {
    CHECK(_addingAttrs)
        << "Please call the \"beginAddingAttrs()\" method before adding attributes.";
    RUNTIME_EX_ASSERT(!hasAttribute(attrName) && attrName.length(),
                      "GLShaderBlockLayout::addAttribute(): attribute " + attrName +
                          " already exists in the layout.");

    CHECK(attrIdx == _attrMap.size())
        << "Trying to add an attribute " << attrName
        << " to GLShaderBlockLayout, but it's being added out of order. It's index is "
        << attrIdx << " but the attr with index " << _attrMap.size()
        << " is next in line to be added.";

    CHECK(_layoutType == ShaderBlockLayoutType::PACKED ||
          _layoutType == ShaderBlockLayoutType::SHARED);

    // TODO(croot): does the appropriate context need to be active?
    GLShaderShPtr shader = _shaderPtr.lock();
    CHECK(shader);

    CHECK(_itemByteSize > 0);

    // get offset for this attribute
    gl::GLint offset = -1;
    if (_bufferType == GLBufferType::SHADER_STORAGE_BUFFER) {
      const gl::GLenum property[1] = {gl::GL_OFFSET};
      MAPD_CHECK_GL_ERROR(glGetProgramResourceiv(shader->getId(),
                                                 gl::GL_BUFFER_VARIABLE,
                                                 attrIdx,
                                                 1,
                                                 property,
                                                 1,
                                                 nullptr,
                                                 &offset));
    } else if (_bufferType == GLBufferType::UNIFORM_BUFFER) {
      MAPD_CHECK_GL_ERROR(glGetActiveUniformsiv(
          shader->getId(), 1, &attrIdx, gl::GL_UNIFORM_OFFSET, &offset));
    }
    CHECK(offset >= 0) << "Attribute " << attrName
                       << " not found. Cannot retrieve its offset.";

    GLBufferAttrType type = getBufferAttrType(T(0), numComponents);
    int enumVal = static_cast<int>(type);
    _attrMap.emplace_back(attrName, type, attrTypeInfo[enumVal].get(), -1, offset);
  }

  void bindToShader(GLShader* activeShader,
                    const uint64_t usedBytes,
                    const uint64_t offsetBytes,
                    const std::string& attr = "",
                    const std::string& shaderAttr = "",
                    const uint32_t numInstancesPerAttr = 0) const final;

  static void _initNumAlignmentBytes();
  static void _initMaxBlockSize();

  GLBufferType _bufferType;
  ShaderBlockLayoutType _layoutType;
  GLShaderWkPtr _shaderPtr;
  bool _addingAttrs;

  friend class ::Rendering::GL::Resources::GLShader;
  friend struct ::Rendering::GL::Resources::detail::ShaderBlockAttrInfo;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLSHADERBLOCKLAYOUT_H_
