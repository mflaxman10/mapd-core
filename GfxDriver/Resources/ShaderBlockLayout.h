#pragma once

#include "GfxDriver/Drivers/GL/Resources/Enums.h"
#include "GfxDriver/Resources/BufferLayout.h"

namespace gfx {

class ShaderBlockLayout : public BaseBufferLayout {
 public:
  ShaderBlockLayout(BufferType buffer_type, ShaderBlockLayoutType layout_type);
  ~ShaderBlockLayout() override;

  bool operator==(const ShaderBlockLayout& layout) const;
  bool operator!=(const ShaderBlockLayout& layout) const;

  ShaderBlockLayoutType getLayoutType() const { return layout_type_; }
  uint64_t getNumBytesInBlock() const {
    CHECK(!adding_attrs_) << "Please call the endAddingAttrs() method before calling "
                             "methods requiring the all attributes to be added.";
    return item_byte_size_;
  }

  uint64_t getNumBytesPerItem() const final { return item_byte_size_; }

  void beginAddingAttrs();
  void endAddingAttrs();

  template <typename T, int num_components = 1>
  void addAttribute(const std::string& attr_name) {
    CHECK(adding_attrs_)
        << "Please call the \"beginAddingAttrs()\" method before adding attributes.";
    RUNTIME_EX_ASSERT(layout_type_ == ShaderBlockLayoutType::kStd140 ||
                          layout_type_ == ShaderBlockLayoutType::kStd430,
                      "Cannot add attribute " + attr_name +
                          ". Attributes can only be added to a std140 or std430 shader "
                          "block layout via this public interface.");

    RUNTIME_EX_ASSERT(!hasAttribute(attr_name) && attr_name.length(),
                      "ShaderBlockLayout::addAttribute(): attribute " + attr_name +
                          " already exists in the layout.");

    BufferAttrType type = getBufferAttrType(T(0), num_components);
    int enum_val = static_cast<int>(type);
    BaseTypeGLSL* type_gl = attr_type_info[enum_val].get();

    // TODO(croot): there's a lot to do to make this fully functional,
    // i.e. supporting matrices and structs, and arrays of all types
    // Starting with the basics.

    int data_size = sizeof(T);
    const auto offset = _addDataFromSizeInternal(data_size, num_components);

    attr_map_.emplace_back(attr_name, type, type_gl, -1, item_byte_size_);
    item_byte_size_ += offset;
  }

  void addAttribute(const std::string& attr_name, const BufferAttrType type);

  // TODO(croot): what about other shader block options (i.e. bindings/locations, matrix
  // storage order, etc.)
  // Storage buffers are marked as readonly
  std::string buildShaderBlockCode(
      const std::string& block_name,
      const std::string& instance_name,
      ShaderBlockStorageQualifierType storage_qualifier_type);

 private:
  uint64_t _addDataFromSizeInternal(const uint64_t data_size,
                                    const uint32_t num_components);

  void bindToMaterial(BindAttributeLambda bind_attribute,
                      const Material& material,
                      const uint64_t used_bytes,
                      const uint64_t offset_bytes,
                      const std::string& attr = "",
                      const std::string& shader_attr = "",
                      const uint32_t num_instances_per_attr = 0) const final;

  BufferType buffer_type_;
  ShaderBlockLayoutType layout_type_;
  bool adding_attrs_;
};

}  // namespace gfx
