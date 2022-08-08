#include "GfxDriver/ShaderCompiler/Library.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <set>

#include <rapidjson/document.h>
#include <rapidjson/error/en.h>
#include <rapidjson/schema.h>
#include <rapidjson/stringbuffer.h>

#include "GfxDriver/RenderError.h"
#include "GfxDriver/ShaderCompiler/JSONSchemas.h"

namespace gfx {

namespace {
static std::unordered_map<std::string, Library::TemplateType> class_name_to_type_map = {
    {"vertex", Library::TemplateType::kVertex},
    {"fragment", Library::TemplateType::kFragment},
    {"geometry", Library::TemplateType::kGeometry},
    {"tess_control", Library::TemplateType::kTessControl},
    {"tess_eval", Library::TemplateType::kTessEval},
    {"compute", Library::TemplateType::kCompute},
    {"ray_gen", Library::TemplateType::kRayGen},
    {"ray_closest_hit", Library::TemplateType::kClosestHit},
    {"ray_miss", Library::TemplateType::kMiss},
    {"ray_intersection", Library::TemplateType::kIntersection},
    {"ray_callable", Library::TemplateType::kCallable},
    {"mesh", Library::TemplateType::kMeshNV},
    {"task", Library::TemplateType::kTaskNV},
    {"glsl", Library::TemplateType::kGlsl},
};

static std::string read_file(const std::string& filename) {
  std::ifstream file(filename);

  RUNTIME_EX_ASSERT(file.is_open(), "Library failed to open file: " + filename + ".");

  std::string buffer;
  file.seekg(0, std::ios::end);
  buffer.reserve(file.tellg());
  file.seekg(0, std::ios::beg);
  buffer.assign((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

  return buffer;
}
}  // namespace

void Library::reset() {
  map_.clear();
}

void Library::addFromManifestFile(const std::string& filename, const std::string& path) {
  using namespace rapidjson;

  LOG(INFO) << "Initializing shader library using manifest: \'" << path + filename << ".";
  std::string json_string = read_file(path + filename);
  RUNTIME_EX_ASSERT(!json_string.empty(), "Shader manifest json string is empty.");

  // Initial parsing
  Document manifest;
  if (manifest.Parse(json_string.c_str()).HasParseError()) {
    // Not a valid JSON
    std::string err(GetParseError_En(manifest.GetParseError()));
    THROW_RUNTIME_EX("Error parsing shader manifest: " + err);
  }

  // Prepare schema validator
  Document sd;
  if (sd.Parse(get_shader_manifest_schema().c_str()).HasParseError()) {
    std::string err(GetParseError_En(sd.GetParseError()));
    LOG(ERROR) << "Invalid shader manifest schema: " + err;
  }
  SchemaDocument schema(sd);
  SchemaValidator validator(schema);

  Document doc;
  if (doc.Parse(json_string.c_str()).HasParseError()) {
    std::string err(GetParseError_En(doc.GetParseError()));
    // Not a valid JSON
    THROW_RUNTIME_EX("Error parsing builder serialization file: " + err);
  }

  // Validate against schema
  if (!doc.Accept(validator)) {
    // Invalid according to schema, build error string.
    StringBuffer sb;
    validator.GetInvalidSchemaPointer().StringifyUriFragment(sb);
    std::string err("Schema validation failed: " + std::string(sb.GetString()) +
                    "\nInvalid keyword: " + validator.GetInvalidSchemaKeyword());
    sb.Clear();
    validator.GetInvalidDocumentPointer().StringifyUriFragment(sb);
    err += std::string("\nDocument pointer: ") + sb.GetString();
    THROW_RUNTIME_EX(err);
  }

  Value& sources = manifest["sources"];
  if (sources.IsArray()) {
    for (auto& source : sources.GetArray()) {
      Value& name = source["filename"];
      Value& file_path = source["file_path"];
      Value& internal_path = source["internal_path"];
      Value& class_name = source["class"];
      Value& language = source["language"];

      std::string internal_name(std::string(internal_path.GetString()) +
                                name.GetString());
      RUNTIME_EX_ASSERT(!contains(internal_name),
                        "Shader already exists in library: " + internal_name);

      std::string external_file(path + file_path.GetString() + "/" + name.GetString());
      std::string code = read_file(external_file);

      RUNTIME_EX_ASSERT(!code.empty(),
                        "Error reading shader file: \"" + external_file + "\".");

      add(internal_name, class_name.GetString(), language.GetString(), code);
    }
  }
}

void Library::add(const std::string& internal_name,
                  const std::string& class_name,
                  const std::string& language,
                  const std::string& code) {
  RUNTIME_EX_ASSERT(!contains(internal_name),
                    "shader already exists in library: " + internal_name);

  // embed the internal name in the item (useful for serialization of Builders)
  map_[internal_name] = {
      internal_name, class_name_to_type_map[class_name], language, code};
}

bool Library::contains(const std::string& filename) const {
  return map_.find(filename) != map_.end();
}

const Library::Item& Library::get(const std::string& filename) const {
  auto itr = map_.find(filename);
  RUNTIME_EX_ASSERT(itr != map_.cend(),
                    "Failed to find shader " + filename + " in library.");
  return itr->second;
}

}  // namespace gfx
