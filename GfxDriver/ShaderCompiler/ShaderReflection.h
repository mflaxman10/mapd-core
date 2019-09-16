#pragma once

#include <unordered_map>

#include "GfxDriver/Enums.h"
#include "GfxDriver/RenderError.h"

namespace GfxDriver {

// POD for API-agnostic reflection results for shaders created by a Builder
// initially an instance of this will be in BuilderImpl::Cache

class ShaderReflection {
 public:
  ShaderReflection();
  ~ShaderReflection() = default;

  struct SetBinding {
    int set;
    int binding;
    SetBinding(int set, int binding) : set(set), binding(binding) {}
    SetBinding(int d) : SetBinding(d, d) {}
    SetBinding() : SetBinding(-1) {}
    bool operator==(const SetBinding& rhs) {
      return set == rhs.set && binding == rhs.binding;
    }
  };

  struct BufferAttrInfo {
    int set;
    int binding;
    int offset;
    int size;
    BufferAttrInfo(int set, int binding, int offset, int size)
        : set(set), binding(binding), offset(offset), size(size) {}
    BufferAttrInfo(int d) : BufferAttrInfo(d, d, d, d) {}
    BufferAttrInfo() : BufferAttrInfo(-1) {}
    bool operator==(const BufferAttrInfo& rhs) {
      return set == rhs.set && binding == rhs.binding && offset == rhs.offset &&
             size == rhs.size;
    }
  };

  void initialize(bool use_vulkan_rules);
  void clear();
  ShaderReflection& operator=(const ShaderReflection& rhs);

  void addVertexAttr(const std::string& name, int location);
  void addSampler(const std::string& name, int set, int binding);
  void addStorageImage(const std::string& name, int set, int binding);
  void addUniformBuffer(const std::string& name, int set, int binding);
  void addShaderStorageBuffer(const std::string& name, int set, int binding);
  void addUniformBufferAttr(const std::string& name,
                            int set,
                            int binding,
                            int offset,
                            int size);
  void addShaderStorageBufferAttr(const std::string& name,
                                  int set,
                                  int binding,
                                  int offset,
                                  int size);

  bool hasVertexAttr(const std::string& name) const;
  bool hasSampler(const std::string& name) const;
  bool hasStorageImage(const std::string& name) const;
  bool hasUniformBuffer(const std::string& name) const;
  bool hasShaderStorageBuffer(const std::string& name) const;
  bool hasUniformBufferAttr(const std::string& name) const;
  bool hasShaderStorageBufferAttr(const std::string& name) const;

  int getVertexAttrLocation(const std::string& name) const;
  int getSamplerSet(const std::string& name) const;
  int getSamplerBinding(const std::string& name) const;
  int getStorageImageSet(const std::string& name) const;
  int getStorageImageBinding(const std::string& name) const;
  int getUniformBufferSet(const std::string& name) const;
  int getUniformBufferBinding(const std::string& name) const;
  int getShaderStorageBufferSet(const std::string& name) const;
  int getShaderStorageBufferBinding(const std::string& name) const;
  const BufferAttrInfo& getUniformBufferAttr(const std::string& name) const;
  const BufferAttrInfo& getShaderStorageBufferAttr(const std::string& name) const;

 private:
  template <typename T>
  class NameToStructMap {
   public:
    using MapType = std::unordered_map<std::string, T>;
    bool contains(const std::string& key) const { return map_.find(key) != map_.end(); }
    const T& find_or_default(const std::string& key) const {
      auto const& itr = map_.find(key);
      if (itr != map_.end()) {
        return itr->second;
      }
      return default_value;
    }
    void clear() { map_.clear(); }
    void insert_unless_different(const std::string& name,
                                 T value,
                                 const std::string& type_name) {
      RUNTIME_EX_ASSERT(map_.try_emplace(name, value).second, type_name + " repeated");
    }
    NameToStructMap<T>& operator=(const NameToStructMap<T>& rhs) {
      map_ = rhs.map_;
      return *this;
    }

   private:
    const T default_value = T(-1);
    MapType map_;
  };

  using NameToLocationMap = NameToStructMap<int>;
  using NameToSetBindingMap = NameToStructMap<SetBinding>;
  using NameToBufferAttrInfoMap = NameToStructMap<BufferAttrInfo>;

  NameToSetBindingMap samplers_;
  NameToSetBindingMap storage_images_;
  NameToSetBindingMap uniform_buffers_;
  NameToSetBindingMap shader_storage_buffers_;
  NameToLocationMap vertex_attr_locations_;
  NameToBufferAttrInfoMap uniform_buffer_attrs_;
  NameToBufferAttrInfoMap shader_storage_buffer_attrs_;

  bool use_vulkan_rules_;

  void validateSet(int set);
};

}  // namespace GfxDriver
