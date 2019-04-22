#ifndef GFXDRIVER_SHADER_COMPILER_SHADERMANAGER_H_
#define GFXDRIVER_SHADER_COMPILER_SHADERMANAGER_H_

#include "../Drivers/GL/TypeGL.h"
#include "Types.h"

#include <string>

namespace GfxDriver {

enum class ShaderStage : uint8_t { kVertex, kFragment, kGeometry };

// TODO(scb): shader cache to speed startup. This will require hashing the input
// shader and possibly even higher level inputs storing the hash with the compiled shader
// blob.

class ShaderManager {
 public:
  explicit ShaderManager(LibraryUqPtr library);
  ~ShaderManager();

  //! Initialize the ShaderManager. Generally only called by the GfxDriver instance
  void init(const std::string& typeDefinesMacro, const std::string& extensionStr);

  //! Retrieve a raw template string from the shader library
  const std::string& getTemplate(const std::string& internal_path) const;

  /**
   * Builder class records all operations internally, to be processed later by
   * ShaderManager to build a Glsl string or Spirv binary. The builder does not retain
   * any state beyond the sequence of operations, so it is safe to retain a Builder for
   * reuse later (or clone one via ShaderManager::cloneBuilder for minor modifications).
   * */
  class Builder {
   public:
    virtual ~Builder() {}

    // Add tag delimiters to a string (utility function, does not retain string)
    // e.g. "useUniform" would become "<useUniform>"
    virtual std::string makeTag(const std::string& name) const = 0;

    //
    // Exact substitutions
    // Currently used by property writers, which build their own tags.
    // TODO(scb): Tag delimiters should be set by Builder, so we'll need
    // to revisit interactions between the builder and the prop writers
    virtual void replaceAll(std::string searchStr, std::string newStr) = 0;

    //
    // Tag marker substitutions.
    // Tags are built automatically from the input string so passing "foo" for tagStr will
    // cause a search for "<foo>"
    //
    // replace the first occurance of the given `tagStr` with `newStr`
    virtual void replaceFirstTag(const std::string& tagStr, std::string newStr) = 0;

    // replace all occurances of the given `tagStr` with `newStr`
    virtual void replaceAllTags(const std::string& tagStr, std::string newStr) = 0;

    // Add secondary template as standalone string
    // (eg) Scale injection, which is independent from the main template
    // TODO(scb): return a token that can be passed to other Builder functions to restrict
    // them to the specific template. This will be useful for generating substrings for
    // the parser
    virtual void addTemplate(std::string templateName) = 0;

    // Replace the given marker with the template. An example would be color conversion
    // subroutine code.
    virtual void replaceTagWithTemplate(const std::string& tagStr,
                                        std::string templateName) = 0;

    //
    // Higher level manipulations.
    // These methods perform more complex operations, either building search tags and
    // substitutions automatically, or performing macro AST changes such as replacing
    // function components. In some cases lexical assumptions are made about the
    // the shaders, such as "useU" + property name indicating a uniform value.
    //
    // Builds a tag "<useU'name'>" and replaces occurances with 0 or 1 to indicate
    // to the shader if the value is a uniform or not
    virtual void setAttributeType(const std::string& name, bool isUniform) = 0;

    // Replace "Type" and "Enum" tags appropriately for both the input and output
    // properties of a Scale.
    virtual void setPropertyInOutTypes(const std::string& propName,
                                       const GL::BaseTypeGL& inType,
                                       const GL::BaseTypeGL& outType) = 0;

    // Insert "newStr" before function declaration "funcDecl". (eg) Used to inject the
    // projection UBO above the projection functions.
    virtual void insertBeforeFunction(std::string funcDecl, std::string newStr) = 0;

    // Replace all instances of the function call (string includes parameters)
    // (eg) used by accumulation rendering to replace 'getDensityColor(pct)' with
    // a call into a Scale function.
    virtual void replaceFunctionCall(std::string origSig, std::string newSig) = 0;

    // Replace the body code of the function definition with a new string.
    virtual void replaceFunctionDefinition(std::string funcName,
                                           std::string newBody,
                                           bool isRequired) = 0;

    // Add a subroutine binding.
    // Required bindings will trigger an error if the subroutine is not found in the
    // shader. Subroutine bindings are resolved after the operator list is processed and
    // all substitutions and injections have been performed. When NOT using Spirv
    // this occurs after shader compilation (necessary to use OpenGL reflection).
    // When using Spirv, substitution happens after parsing of the glsl but before
    // creation of the Spirv binary (by manipulating the callgraph in the parse tree).
    virtual void addSubroutineBinding(std::string call,
                                      std::string target,
                                      bool isRequired) = 0;

    // Get the subroutine map from this builder. Only used by ScaleAccumRender,
    // all other accesses to the map use ShaderManager::mergeSubroutineMaps
    // TODO(scb) remove when possible
    virtual const SubroutineMap& getSubroutineMap() const = 0;

    // Clear the list of operators while preserving the base template
    virtual void clearOperators() = 0;
  };

  using BuilderUqPtr = std::unique_ptr<Builder>;

  BuilderUqPtr createBuilder(const std::string& templateName) const;
  BuilderUqPtr cloneBuilder(const Builder& src) const;

  // Build a raw glsl string with no additional preamble code. This is intended as
  // a stop-gap to allow scales to use builders without fundamentally changing
  // processes which requires replacing a function body with a generated string.
  std::string buildGlslSubString(const Builder& builder) const;

  // Process operators and return a string suitable for final compilation, including
  // version tag and type defines.
  std::string buildGlsl(const Builder& builder) const;

  // Returns a concatenated SubroutineMap that spans an array of builders.
  // The vector of Builders should contain the 2 or 3 Builders required for the
  // complete shader program: vertex, fragment, geometry(optional).
  // NOTE: This aligns with the current implementation where the GfxDriver's GLShader
  // expects a single map for the shader program, which it then has to sift via GL
  // reflection back into shader stages. This can be improved by reworking GLShader to
  // accept a vector of maps (one per used stage), which aligns better with what OpenGL
  // needs (subroutine bindings are per stage), and Spirv (stages are kept separate).
  // TODO(scb) remove these when possible
  SubroutineMap mergeSubroutineMaps(const std::vector<BuilderUqPtr>& builders) const;

#ifdef HAVE_SPIRV
  bool validateShader(const std::string& shaderSource,
                      ShaderStage eShaderStage,
                      bool automapLocations,
                      bool useSpvRules,
                      bool useVulkanRules,
                      bool dumpAST);

  bool generateSpirv(const std::string& shaderSource,
                     ShaderStage eShaderStage,
                     Spirv* outSpirv,
                     bool automapLocations,
                     bool useVulkanRules,
                     bool saveDisassembly);
#endif

  // No default ctor / no copy
  ShaderManager() = delete;
  ShaderManager(const ShaderManager&) = delete;
  ShaderManager& operator=(const ShaderManager&) = delete;

 private:
  LibraryUqPtr _library;
  std::string _typeDefinesMacro;
  std::string _extensionStr;

#ifdef HAVE_SPIRV
  GlslangWrapperUqPtr _glslangWrapper;
#endif

  std::string _processOperators(const Builder& builder) const;
};

}  // namespace GfxDriver
#endif  // GFXDRIVER_SHADER_COMPILER_SHADERMANAGER_H_
