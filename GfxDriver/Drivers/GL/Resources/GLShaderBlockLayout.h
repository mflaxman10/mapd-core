#ifndef GFXDRIVER_GL_RESOURCES_GLSHADERBLOCKLAYOUT_H_
#define GFXDRIVER_GL_RESOURCES_GLSHADERBLOCKLAYOUT_H_

#include "Enums.h"
#include "GLBufferLayout.h"
#include "GLShader.h"

namespace GfxDriver {
namespace GL {

class GLShaderBlockLayout : public GLBaseBufferLayout {
 public:
  GLShaderBlockLayout(BufferType bufferType, ShaderBlockLayoutType layoutType);
  ~GLShaderBlockLayout() override;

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
    RUNTIME_EX_ASSERT(_layoutType == ShaderBlockLayoutType::kStd140 ||
                          _layoutType == ShaderBlockLayoutType::kStd430,
                      "Cannot add attribute " + attrName +
                          ". Attributes can only be added to a std140 or std430 shader "
                          "block layout via this public interface.");

    RUNTIME_EX_ASSERT(!hasAttribute(attrName) && attrName.length(),
                      "GLShaderBlockLayout::addAttribute(): attribute " + attrName +
                          " already exists in the layout.");

    BufferAttrType type = getBufferAttrType(T(0), numComponents);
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

  void addAttribute(const std::string& attrName, const BufferAttrType type);

  // TODO(croot): what about other shader block options (i.e. bindings/locations, matrix
  // storage order, etc.)
  std::string buildShaderBlockCode(const std::string& blockName,
                                   const std::string& instanceName,
                                   ShaderBlockStorageQualifierType storageQualifierType);

  static uint64_t getUniformBufferAlignmentBytes();
  static uint64_t getShaderStorageBufferAlignmentBytes();

 private:
  GLShaderBlockLayout(BufferType bufferType,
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
  void addUniformAttrWithOffset(const std::string& attrName, gl::GLuint attrIdx) {
    CHECK(_addingAttrs)
        << "Please call the \"beginAddingAttrs()\" method before adding attributes.";
    RUNTIME_EX_ASSERT(!hasAttribute(attrName) && attrName.length(),
                      "GLShaderBlockLayout::addUniformAttrWithOffset(): attribute " +
                          attrName + " already exists in the layout.");

    // TODO(croot): does the appropriate context need to be active?
    GLShaderShPtr shader = _shaderPtr.lock();
    CHECK(shader);

    // get offset for this attribute
    gl::GLint offset = -1;
    if (_bufferType == BufferType::kShaderStorageBuffer) {
      const gl::GLenum property[1] = {gl::GL_OFFSET};
      MAPD_CHECK_GL_ERROR(glGetProgramResourceiv(shader->getResourceHandle(),
                                                 gl::GL_BUFFER_VARIABLE,
                                                 attrIdx,
                                                 1,
                                                 property,
                                                 1,
                                                 nullptr,
                                                 &offset));
    } else if (_bufferType == BufferType::kUniformBuffer) {
      MAPD_CHECK_GL_ERROR(glGetActiveUniformsiv(
          shader->getResourceHandle(), 1, &attrIdx, gl::GL_UNIFORM_OFFSET, &offset));
    }
    CHECK(offset >= 0) << "Attribute " << attrName
                       << " not found. Cannot retrieve its offset.";

    BufferAttrType type = getBufferAttrType(T(0), numComponents);
    int enumVal = static_cast<int>(type);
    _attrMap.emplace_back(attrName, type, attrTypeInfo[enumVal].get(), -1, offset);

    // simon.eves 12/6/18
    // this method should now work for all four ShaderBlockLayoutTypes
    // we just need to ensure that _itemByteSize is valid when we're done
    // the size should be the offset of the last item plus the size of the last item
    // but we don't necessarily get items in offset order, so do a max
    _itemByteSize = std::max(_itemByteSize,
                             offset + _addDataFromSizeInternal(sizeof(T), numComponents));
  }

  void bindToShader(GLShader* activeShader,
                    const uint64_t usedBytes,
                    const uint64_t offsetBytes,
                    const std::string& attr = "",
                    const std::string& shaderAttr = "",
                    const uint32_t numInstancesPerAttr = 0) const final;

  static void _initNumAlignmentBytes();
  static void _initMaxBlockSize();

  BufferType _bufferType;
  ShaderBlockLayoutType _layoutType;
  GLShaderWkPtr _shaderPtr;
  bool _addingAttrs;

  friend class ::GfxDriver::GL::GLShader;
  friend struct ::GfxDriver::GL::ShaderBlockAttrInfo;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLSHADERBLOCKLAYOUT_H_
