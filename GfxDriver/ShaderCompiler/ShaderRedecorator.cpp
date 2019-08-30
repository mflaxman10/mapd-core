#include "GfxDriver/ShaderCompiler/ShaderRedecorator.h"
#include "GfxDriver/ShaderCompiler/ShaderReflection.h"
#include "Shared/Logger.h"

#include <spirv_cross/spirv.hpp>
#include <spirv_cross/spirv_glsl.hpp>
#include <spirv_cross/spirv_parser.hpp>

#include <string_view>

#define DEBUG_LOG_REFLECTION false

namespace GfxDriver {

ShaderRedecorator::ShaderRedecorator()
    : use_vulkan_rules_(false)
    , num_vertex_attr_locations_(0)
    , num_gl_sampler_bindings_(0)
    , num_gl_storage_image_bindings_(0) {}

ShaderRedecorator::~ShaderRedecorator() {
  clear();
}

void ShaderRedecorator::initialize(bool use_vulkan_rules,
                                   const std::string& shader_name) {
  clear();
  use_vulkan_rules_ = use_vulkan_rules;
  shader_name_ = shader_name;
}

void ShaderRedecorator::clear() {
  shader_name_.clear();
  num_vertex_attr_locations_ = 0;
  num_gl_sampler_bindings_ = 0;
  num_gl_storage_image_bindings_ = 0;
  num_bindings_for_set_.clear();
}

namespace {

enum class LocalResourceType {
  kVertexAttr,
  kUniformBuffer,
  kShaderStorageBuffer,
  kSampledImage,
  kStorageImage
};

void validate_buffer_attr_type(const spirv_cross::SPIRType::BaseType& base_type) {
  switch (base_type) {
    // these are the only types we currently support in UBO and SSBO
    case spirv_cross::SPIRType::BaseType::Int:
    case spirv_cross::SPIRType::BaseType::UInt:
    case spirv_cross::SPIRType::BaseType::Int64:
    case spirv_cross::SPIRType::BaseType::UInt64:
    case spirv_cross::SPIRType::BaseType::Float:
    case spirv_cross::SPIRType::BaseType::Double:
      return;
    default:
      break;
  }
  CHECK(false) << "Unsupported type (" << (int)base_type << ") in UBO/SSBO";
}

std::string execution_model_to_string(spv::ExecutionModel execution_model) {
  switch (execution_model) {
    case spv::ExecutionModelVertex:
      return "Vertex";
    case spv::ExecutionModelFragment:
      return "Fragment";
    case spv::ExecutionModelGeometry:
      return "Geometry";
    default:
      return "spv::ExecutionModel(" + std::to_string(execution_model) + ")";
  }
}

std::string array_suffix(uint32_t array_size) {
  std::string result;
  if (array_size > 0) {
    result = "[" + std::to_string(array_size) + "]";
  }
  return result;
}

std::string local_resource_type_to_string(LocalResourceType local_resource_type) {
  switch (local_resource_type) {
    case LocalResourceType::kVertexAttr:
      return "Vertex Attr";
    case LocalResourceType::kUniformBuffer:
      return "Uniform Buffer";
    case LocalResourceType::kShaderStorageBuffer:
      return "Shader Storage Buffer";
    case LocalResourceType::kSampledImage:
      return "Sampler";
    case LocalResourceType::kStorageImage:
      return "Storage Image";
    default:
      return "UNKNOWN";
  }
}

std::string decoration_to_string(spv::Decoration decoration) {
  switch (decoration) {
    case spv::DecorationDescriptorSet:
      return "Set";
    case spv::DecorationBinding:
      return "Binding";
    case spv::DecorationLocation:
      return "Location";
    default:
      return "UNKNOWN";
  }
}

}  // namespace

void ShaderRedecorator::redecorate(spirv_t& spirv, ShaderReflection& reflection) {
  CHECK(!use_vulkan_rules_);
  redecorateInternal(spirv, -1, reflection);
}

void ShaderRedecorator::redecorate(spirv_t& spirv,
                                   int set,
                                   ShaderReflection& reflection) {
  CHECK(use_vulkan_rules_);
  redecorateInternal(spirv, set, reflection);
}

void ShaderRedecorator::redecorateInternal(spirv_t& spirv,
                                           int set,
                                           ShaderReflection& reflection) {
  // pass the blob to a compiler and get the resources
  spirv_cross::CompilerGLSL compiler(spirv);
  spirv_cross::ShaderResources resources = compiler.get_shader_resources();

  // blob should have only one entry point
  auto entry_points_and_stages = compiler.get_entry_points_and_stages();
  CHECK(entry_points_and_stages.size() == 1);
  const auto& execution_model = entry_points_and_stages[0].execution_model;

  // log blob
  LOG_IF(INFO, DEBUG_LOG_REFLECTION)
      << "  Redecorating SPIR-V blob for " << execution_model_to_string(execution_model)
      << " shader '" << shader_name_ << "' (" << std::to_string(spirv.size())
      << " words)";

  // first binding for this set?
  if (num_bindings_for_set_.find(set) == num_bindings_for_set_.end()) {
    num_bindings_for_set_.insert({set, 0});
  }

  // initialize the reflection
  reflection.initialize(use_vulkan_rules_);

  // helper lambdas
  auto validate_decoration_placeholder = [&compiler](
                                             uint32_t id,
                                             const LocalResourceType local_resource_type,
                                             std::string_view name,
                                             const spv::Decoration decoration) {
    CHECK(compiler.has_decoration(id, decoration))
        << "    " << local_resource_type_to_string(local_resource_type) << " '" << name
        << "' has no existing " << decoration_to_string(decoration) << " decoration!";
    auto const& existing_decoration = compiler.get_decoration(id, decoration);
    CHECK(existing_decoration == kUninitializedDecoration)
        << "    " << local_resource_type_to_string(local_resource_type) << " '" << name
        << "' has invalid existing " << decoration_to_string(decoration)
        << " decoration (" << existing_decoration << ")";
  };
  auto update_decoration = [&compiler, &spirv](
                               uint32_t id,
                               const LocalResourceType local_resource_type,
                               std::string_view name,
                               const spv::Decoration decoration,
                               const uint32_t decoration_value) {
    uint32_t offset = 0;
    CHECK(compiler.get_binary_offset_for_decoration(id, decoration, offset))
        << "    " << local_resource_type_to_string(local_resource_type) << " '" << name
        << "' has no binary offset for " << decoration_to_string(decoration)
        << " decoration!";
    spirv[offset] = decoration_value;
  };
  auto get_resource_count = [&compiler](uint32_t type_id) -> uint32_t {
    const auto& type = compiler.get_type(type_id);
    CHECK(type.array.size() < 2) << "Multi-dimensional arrays not supported!";
    return type.array.size() ? type.array[0] : 1;
  };

  // capture vertex stage input attributes and assign locations
  if (execution_model == spv::ExecutionModelVertex) {
    if (resources.stage_inputs.size()) {
      LOG_IF(INFO, DEBUG_LOG_REFLECTION)
          << "  " << resources.stage_inputs.size() << " Vertex Inputs";
      for (auto& input : resources.stage_inputs) {
        validate_decoration_placeholder(input.id,
                                        LocalResourceType::kVertexAttr,
                                        input.name,
                                        spv::DecorationLocation);

        // how many locations?
        uint32_t num_locations = get_resource_count(input.type_id);

        // assign location(s)
        const auto vertex_attr_location = num_vertex_attr_locations_;
        num_vertex_attr_locations_ += num_locations;

        // write the new location back to the SPIRV blob
        update_decoration(input.id,
                          LocalResourceType::kVertexAttr,
                          input.name,
                          spv::DecorationLocation,
                          vertex_attr_location);

        // and store in reflection
        reflection.addVertexAttr(input.name, vertex_attr_location);

        // log
        LOG_IF(INFO, DEBUG_LOG_REFLECTION)
            << "    Vertex Attr '" << input.name << array_suffix(num_locations)
            << "' assigned location " << vertex_attr_location;
      }
    } else {
      LOG_IF(INFO, DEBUG_LOG_REFLECTION) << "  No Vertex Inputs";
    }
  }

  auto decorate_buffers =
      [&](const spirv_cross::SmallVector<spirv_cross::Resource>& buffers,
          LocalResourceType local_resource_type) {
        for (auto& buffer : buffers) {
          // validate set (Vulkan only) and binding
          if (use_vulkan_rules_) {
            validate_decoration_placeholder(buffer.id,
                                            local_resource_type,
                                            buffer.name,
                                            spv::DecorationDescriptorSet);
          }
          validate_decoration_placeholder(
              buffer.id, local_resource_type, buffer.name, spv::DecorationBinding);

          // how many bindings?
          uint32_t num_bindings = get_resource_count(buffer.type_id);

          // assign binding(s)
          const auto buffer_binding = num_bindings_for_set_[set];
          num_bindings_for_set_[set] += num_bindings;

          // write the new set (Vulkan only) and binding back to the SPIRV blob
          if (use_vulkan_rules_) {
            update_decoration(buffer.id,
                              local_resource_type,
                              buffer.name,
                              spv::DecorationDescriptorSet,
                              set);
          }
          update_decoration(buffer.id,
                            local_resource_type,
                            buffer.name,
                            spv::DecorationBinding,
                            buffer_binding);

          // and store in reflection
          if (local_resource_type == LocalResourceType::kShaderStorageBuffer) {
            reflection.addShaderStorageBuffer(buffer.name, set, buffer_binding);
          } else {
            reflection.addUniformBuffer(buffer.name, set, buffer_binding);
          }

          // capture buffer contents
          auto& buffer_type = compiler.get_type(buffer.base_type_id);
          size_t buffer_size = compiler.get_declared_struct_size(buffer_type);
          uint32_t buffer_member_count = buffer_type.member_types.size();

          // log
          LOG_IF(INFO, DEBUG_LOG_REFLECTION)
              << "    " << local_resource_type_to_string(local_resource_type) << " '"
              << buffer.name << array_suffix(num_bindings) << "' assigned binding "
              << buffer_binding << ", requires " << buffer_size << " bytes and has "
              << buffer_member_count << " members";

          // iterate members
          for (uint32_t i = 0; i < buffer_member_count; i++) {
            auto const& member_type = compiler.get_type(buffer_type.member_types[i]);
            auto const& member_name = compiler.get_member_name(buffer_type.self, i);
            auto const member_offset = compiler.type_struct_member_offset(buffer_type, i);
            auto const member_size =
                compiler.get_declared_struct_member_size(buffer_type, i);

            if (member_type.basetype == spirv_cross::SPIRType::Struct) {
              LOG_IF(INFO, DEBUG_LOG_REFLECTION) << "      Struct '" << member_name
                                                 << "' has total size " << member_size;

              // iterate children and flatten
              uint32_t struct_member_count = member_type.member_types.size();
              for (uint32_t j = 0; j < struct_member_count; j++) {
                // get child
                auto const& child_member_type =
                    compiler.get_type(member_type.member_types[j]);
                auto const& child_member_name =
                    compiler.get_member_name(member_type.self, j);
                auto const child_member_offset =
                    compiler.type_struct_member_offset(member_type, j);
                auto const child_member_size =
                    compiler.get_declared_struct_member_size(member_type, j);

                // validate type
                CHECK(child_member_type.basetype != spirv_cross::SPIRType::Struct)
                    << "Nested structs not supported in UBO/SSBO";
                validate_buffer_attr_type(child_member_type.basetype);

                // full name and offset
                // add prefix only for UBO elements
                // SSBO elements are referred to only by child name
                std::string child_full_name = child_member_name;
                if (local_resource_type == LocalResourceType::kUniformBuffer) {
                  child_full_name = member_name + "." + child_full_name;
                }
                uint32_t child_full_offset = member_offset + child_member_offset;

                // store in reflection
                if (local_resource_type == LocalResourceType::kShaderStorageBuffer) {
                  reflection.addShaderStorageBufferAttr(child_full_name,
                                                        set,
                                                        buffer_binding,
                                                        child_full_offset,
                                                        child_member_size);
                } else {
                  reflection.addUniformBufferAttr(child_full_name,
                                                  set,
                                                  buffer_binding,
                                                  child_full_offset,
                                                  child_member_size);
                }

                LOG_IF(INFO, DEBUG_LOG_REFLECTION)
                    << "        '" << child_full_name << "' has offset "
                    << child_member_offset << ", size " << child_member_size;
              }
            } else {
              // validate type
              validate_buffer_attr_type(member_type.basetype);

              // store in reflection
              if (local_resource_type == LocalResourceType::kShaderStorageBuffer) {
                reflection.addShaderStorageBufferAttr(
                    member_name, set, buffer_binding, member_offset, member_size);
              } else {
                reflection.addUniformBufferAttr(
                    member_name, set, buffer_binding, member_offset, member_size);
              }

              LOG_IF(INFO, DEBUG_LOG_REFLECTION)
                  << "      '" << member_name << "' has offset " << member_offset
                  << ", size " << member_size;
            }
          }
        }
      };

  auto decorate_opaque_uniforms =
      [&](const spirv_cross::SmallVector<spirv_cross::Resource>& resources,
          LocalResourceType local_resource_type) {
        for (auto& resource : resources) {
          if (use_vulkan_rules_) {
            validate_decoration_placeholder(resource.id,
                                            local_resource_type,
                                            resource.name,
                                            spv::DecorationDescriptorSet);
          }
          validate_decoration_placeholder(
              resource.id, local_resource_type, resource.name, spv::DecorationBinding);

          // how many bindings?
          uint32_t num_bindings = get_resource_count(resource.type_id);

          uint32_t uniform_binding;
          if (use_vulkan_rules_) {
            // assign binding(s)
            uniform_binding = num_bindings_for_set_[set];
            num_bindings_for_set_[set] += num_bindings;
          } else if (local_resource_type == LocalResourceType::kSampledImage) {
            // assign GL sampler binding(s)
            uniform_binding = num_gl_sampler_bindings_;
            num_gl_sampler_bindings_ += num_bindings;
          } else {
            // assign GL storage image binding(s)
            uniform_binding = num_gl_storage_image_bindings_;
            num_gl_storage_image_bindings_ += num_bindings;
          }

          // log
          LOG_IF(INFO, DEBUG_LOG_REFLECTION)
              << "    " << local_resource_type_to_string(local_resource_type) << " '"
              << resource.name << array_suffix(num_bindings)
              << "' assigned uniform binding " << uniform_binding;

          // write the new set and binding back to the SPIRV blob
          if (use_vulkan_rules_) {
            // update set and binding
            update_decoration(resource.id,
                              local_resource_type,
                              resource.name,
                              spv::DecorationDescriptorSet,
                              set);
          }
          update_decoration(resource.id,
                            local_resource_type,
                            resource.name,
                            spv::DecorationBinding,
                            uniform_binding);

          // and store in reflection
          if (local_resource_type == LocalResourceType::kSampledImage) {
            reflection.addSampler(resource.name, set, uniform_binding);
          } else {
            reflection.addStorageImage(resource.name, set, uniform_binding);
          }
        }
      };

  // process uniform buffers
  if (resources.uniform_buffers.size()) {
    LOG_IF(INFO, DEBUG_LOG_REFLECTION)
        << "  " << resources.uniform_buffers.size() << " Uniform Buffers";
    decorate_buffers(resources.uniform_buffers, LocalResourceType::kUniformBuffer);
  } else {
    LOG_IF(INFO, DEBUG_LOG_REFLECTION) << "  No Uniform Buffers";
  }

  // process shader storage buffers
  if (resources.storage_buffers.size()) {
    LOG_IF(INFO, DEBUG_LOG_REFLECTION)
        << "  " << resources.storage_buffers.size() << " Shader Storage Buffers";
    decorate_buffers(resources.storage_buffers, LocalResourceType::kShaderStorageBuffer);
  } else {
    LOG_IF(INFO, DEBUG_LOG_REFLECTION) << "  No Shader Storage Buffers";
  }

  // process sampled images
  if (resources.sampled_images.size()) {
    LOG_IF(INFO, DEBUG_LOG_REFLECTION)
        << "  " << resources.sampled_images.size() << " Sampled Images";
    decorate_opaque_uniforms(resources.sampled_images, LocalResourceType::kSampledImage);
  } else {
    LOG_IF(INFO, DEBUG_LOG_REFLECTION) << "  No Sampled Images";
  }

  // process storage images
  if (resources.storage_images.size()) {
    LOG_IF(INFO, DEBUG_LOG_REFLECTION)
        << "  " << resources.storage_images.size() << " Storage Images";
    decorate_opaque_uniforms(resources.storage_images, LocalResourceType::kStorageImage);
  } else {
    LOG_IF(INFO, DEBUG_LOG_REFLECTION) << "  No Storage Images";
  }

  // Vulkan things that we shouldn't see with our shaders (yet)
  CHECK(resources.separate_images.size() == 0);
  CHECK(resources.separate_samplers.size() == 0);
  CHECK(resources.subpass_inputs.size() == 0);
}

}  // namespace GfxDriver
