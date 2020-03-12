#pragma once

#include <string>
#include <string_view>

#include <boost/noncopyable.hpp>

#include "GfxDriver/ShaderCompiler/Types.h"
#include "GfxDriver/TypeGLSL.h"

namespace gfx {

// TODO(scb): shader cache to speed startup. This will require hashing the input
// shader and possibly even higher level inputs storing the hash with the compiled shader
// blob.

class ShaderManager : boost::noncopyable {
 public:
  explicit ShaderManager(LibraryUqPtr library);
  ShaderManager() = delete;
  ~ShaderManager();

  //! Initialize the ShaderManager. Generally only called by the GfxDriver instance
  void init(std::string_view extension_str);

  //! Retrieve a raw template string from the shader library
  const std::string& getTemplate(const std::string& internal_path) const;

  /**
   * Builder class records all operations internally, to be processed later by
   * ShaderManager to build a Spirv binary. Internally it maintains a cache of generated
   * results once the spirv has been built. This cache will be automatically invalidated
   * and regenerated if operations are added.
   *
   * The Builder does not retain any external state (it is self contained), so it is safe
   * to retain a Builder for reuse later, or clone one via ShaderManager::cloneBuilder for
   * additional operations.
   *
   * Operation recording is a forward only process, there is currently no way to reset
   * a Builder or remove operations. If operation removal is desired, this must be added
   * as a specific Operator internally so a serialized Builder accurately records the
   * process.
   * */
  class Builder {
   public:
    // classic enum for bit ops
    enum Requires { kNothing = 0x00, kSaveArtifacts = 0x02 };

    struct ConstructionArgs {
      std::string template_name;
      Requires requires;
      std::string entry_point;
      ConstructionArgs(std::string template_name,
                       Requires requires = Requires::kNothing,
                       std::string entry_point = std::string())
          : template_name(std::move(template_name))
          , requires(requires)
          , entry_point(std::move(entry_point)) {}
      ConstructionArgs() = delete;
    };

    virtual ~Builder() {}

    // Get the pipeline stage being built
    virtual ShaderStage getShaderStage() const = 0;

    // Get the entry point. An empty string indicates 'main'
    virtual const std::string& getEntryPoint() const = 0;

    // Add tag delimiters to a string (utility function, does not retain string)
    // e.g. "useUniform" would become "<useUniform>"
    // DEPRECATED - Do not add to anything new!
    virtual std::string makeTag(const std::string& name) const = 0;

    // Preamble string control (included immediately after #version tag)
    virtual void addPreambleString(std::string str) = 0;

    //
    // Exact substitutions
    // Currently used by property writers, which build their own tags.
    // TODO(scb): Tag delimiters should be set by Builder, so we'll need
    // to revisit interactions between the builder and the prop writers
    virtual void replaceAll(std::string search_str, std::string new_str) = 0;

    //
    // Tag marker substitutions.
    // Tags are built automatically from the input string so passing "foo" for tag_str
    // will cause a search for "<foo>"
    //
    // replace the first occurance of the given `tag_str` with `new_str`
    virtual void replaceFirstTag(std::string tag_str, std::string new_str) = 0;

    // replace all occurances of the given `tag_str` with `new_str`
    virtual void replaceAllTags(std::string tag_str, std::string new_str) = 0;

    // Add secondary template as standalone string
    // TODO(scb): Only used by AccumTx extents/stddev. Reorganize afer we drop GLSL
    virtual void prependTemplate(std::string template_name) = 0;

    // Replace the given marker with the template. This is only used by the pure GLSL
    // path for color conversion code injection.
    // TODO(scb): Remove once we go full Spirv
    virtual void replaceTagWithTemplate(std::string tag_str,
                                        std::string template_name) = 0;

    //
    // Higher level manipulations.
    // These methods perform more complex operations, either building search tags and
    // substitutions automatically, or performing parse tree changes such as replacing
    // function components. In some cases lexical assumptions are made about the
    // the shaders, such as "useU" + property name indicating a uniform value.
    //
    // Builds a tag "<useU'name'>" and replaces occurances with 0 or 1 to indicate
    // to the shader if the value is a uniform or not
    virtual void setAttributeType(const std::string& name, bool is_uniform) = 0;

    // Replace "Type" and "Enum" tags appropriately for both the input and output
    // properties of a Scale.
    virtual void setPropertyInOutTypes(const std::string& prop_name,
                                       const BaseTypeGLSL& in_type,
                                       const BaseTypeGLSL& out_type) = 0;

    // Insert "new_str" before function declaration "func_decl". (eg) Used to inject the
    // projection UBO above the projection functions.
    virtual void insertBeforeFunction(std::string func_decl, std::string new_str) = 0;

    // Replace all instances of the function call (string includes parameters)
    // (eg) used by accumulation rendering to replace 'getDensityColor(pct)' with
    // a call into a Scale function.
    virtual void replaceFunctionCall(std::string orig_sig, std::string new_sig) = 0;

    // Replace a function definition with an entirely new string. This is typically a new
    // function and other supporting components. This could include additional functions,
    // UBOs, etc. This is mainly used to inject a Scale into a Mark.
    virtual void replaceFunctionDefinition(std::string func_name,
                                           std::string new_code,
                                           bool is_required) = 0;

    // Add a subroutine binding.
    // Required bindings will trigger an error if the subroutine is not found in the
    // shader. Subroutine bindings are resolved after the operator list is processed and
    // all substitutions and injections have been performed. Substitution happens after
    // parsing of the glsl but before creation of the Spirv binary (by manipulating the
    // callgraph in the parse tree).
    virtual void addSubroutineBinding(std::string call,
                                      std::string target,
                                      bool is_required) = 0;
  };

  using BuilderShPtr = std::shared_ptr<Builder>;
  using BuilderShPtrVector = std::vector<BuilderShPtr>;

  BuilderShPtr createBuilder(
      const std::string& template_name,
      const Builder::Requires requires = Builder::Requires::kNothing,
      const std::string& entry_point = std::string()) const;

  BuilderShPtrVector createBuilderVector(
      const std::vector<Builder::ConstructionArgs>& args_vector) const;

  BuilderShPtr cloneBuilder(const Builder& src) const;
  BuilderShPtrVector cloneBuilderVector(const BuilderShPtrVector& src) const;

  // Build a raw glsl string with no additional preamble code. This is intended as
  // a stop-gap to allow scales to use builders without fundamentally changing
  // processes which requires replacing a function body with a generated string.
  std::string buildGlslSubString(const Builder& builder) const;

  // Process operators, invoke glslang, and return a spirv binary suitable for final
  // specialization (OpenGL spirv only, no Vulkan rules yet).
  spirv_t buildSpirv(Builder& builder,
                     bool use_vulkan_rules,
                     bool save_artifacts = false) const;

  // Fetch a reference to the ShaderReflection object in the cache for this builder
  ShaderReflection& getReflection(Builder& builder) const;
  const ShaderReflection& getReflection(const Builder& builder) const;

  // Saves all available artifacts for a processed Builder.
  // If shader compilation fails, this will be called to save all available artifacts
  // This can also be called by QueryRendererContext if the Vega usermeta property
  // specifies saving artifact data (usually for tests).
  // sub_directory will be created within the global artifact path location (if it exists)
  void saveArtifacts(const Builder& builder,
                     const std::string& sub_directory = std::string(),
                     ShaderArtifactTypeBits type = ShaderArtifactTypeBits::kAll) const;

  // Deserialization (used by test fixtures).
  BuilderShPtr deserializeBuilder(const std::string& serialized_json);

 private:
  LibraryUqPtr library_;
  std::string extension_str_;

  bool can_save_artifacts_;
  ShaderArtifactTypeBits always_save_artifacts_;
  std::string artifact_path_;

  GlslangWrapperUqPtr glslang_wrapper_;

  // <source, preamble>
  using ProcessResult = std::pair<std::string, std::string>;
  ProcessResult processOperators(const Builder& builder, SubroutineMap* rebind_map) const;

  void serializeBuilder(const Builder& builder, const std::string& filename) const;
};

}  // namespace gfx
