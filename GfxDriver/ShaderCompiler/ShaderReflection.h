#pragma once

#include <unordered_map>
#include <vector>

#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Enums.h"

namespace GfxDriver {

// POD for API-agnostic reflection results for shaders created by a Builder
// initially an instance of this will be in BuilderImpl::Cache

class ShaderReflection {
 public:
  ShaderReflection();
  ~ShaderReflection() = default;

  struct ItemInfo {
    int set;
    int binding_or_location;
    int offset;
    int block_or_array_size;
    ItemInfo(int set, int binding_or_location, int offset, int block_or_array_size)
        : set(set)
        , binding_or_location(binding_or_location)
        , offset(offset)
        , block_or_array_size(block_or_array_size) {}
    ItemInfo() : ItemInfo(-1, -1, -1, -1) {}
    bool operator==(const ItemInfo& rhs) {
      return set == rhs.set && binding_or_location == rhs.binding_or_location &&
             offset == rhs.offset && block_or_array_size == rhs.block_or_array_size;
    }
  };

  void initialize(bool use_vulkan_rules);
  void clear();
  ShaderReflection& operator=(const ShaderReflection& rhs);

  void addVertexAttr(const std::string& name, int location, int array_size);
  void addSampler(const std::string& name, int set, int binding, int array_size);
  void addStorageImage(const std::string& name, int set, int binding, int array_size);
  void addUniformBuffer(const std::string& name, int set, int binding, int block_size);
  void addShaderStorageBuffer(const std::string& name,
                              int set,
                              int binding,
                              int block_size);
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
  int getVertexAttrArraySize(const std::string& name) const;
  int getSamplerSet(const std::string& name) const;
  int getSamplerBinding(const std::string& name) const;
  int getSamplerArraySize(const std::string& name) const;
  int getStorageImageSet(const std::string& name) const;
  int getStorageImageBinding(const std::string& name) const;
  int getStorageImageArraySize(const std::string& name) const;
  int getUniformBufferSet(const std::string& name) const;
  int getUniformBufferBinding(const std::string& name) const;
  int getUniformBufferBlockSize(const std::string& name) const;
  int getShaderStorageBufferSet(const std::string& name) const;
  int getShaderStorageBufferBinding(const std::string& name) const;
  int getShaderStorageBufferBlockSize(const std::string& name) const;
  const ItemInfo& getUniformBufferAttrItemInfo(const std::string& name) const;
  const ItemInfo& getShaderStorageBufferAttrItemInfo(const std::string& name) const;

  using NameVector = std::vector<std::string_view>;
  const NameVector getAllUniformBufferNames() const;
  // add other getAll*Names() as required

 private:
  class NameToItemInfoMap {
   public:
    using MapType = std::unordered_map<std::string, ItemInfo>;
    bool contains(const std::string& key) const { return map_.find(key) != map_.end(); }
    const ItemInfo& find_or_default(const std::string& key) const {
      auto const& itr = map_.find(key);
      if (itr != map_.end()) {
        return itr->second;
      }
      return default_item_info;
    }
    void clear() { map_.clear(); }
    const MapType& the_map() const { return map_; }
    void insert_unless_different(const std::string& name,
                                 ItemInfo value,
                                 const std::string& type_name) {
      RUNTIME_EX_ASSERT(map_.try_emplace(name, value).second, type_name + " repeated");
    }
    NameToItemInfoMap& operator=(const NameToItemInfoMap& rhs) {
      map_ = rhs.map_;
      return *this;
    }

   private:
    const ItemInfo default_item_info;
    MapType map_;
  };

  NameToItemInfoMap samplers_;
  NameToItemInfoMap storage_images_;
  NameToItemInfoMap uniform_buffers_;
  NameToItemInfoMap shader_storage_buffers_;
  NameToItemInfoMap vertex_attr_locations_;
  NameToItemInfoMap uniform_buffer_attrs_;
  NameToItemInfoMap shader_storage_buffer_attrs_;

  bool use_vulkan_rules_;

  void validateSet(int set);
};

}  // namespace GfxDriver
