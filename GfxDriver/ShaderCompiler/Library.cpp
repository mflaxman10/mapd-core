#include "Library.h"
#include "../RenderError.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <set>

namespace GfxDriver {
namespace ShaderCompiler {

static std::string readFile(const std::string& filename) {
  std::ifstream file(filename);

  RUNTIME_EX_ASSERT(file.is_open(), "Library failed to open file: " + filename + ".");

  std::string buffer;
  file.seekg(0, std::ios::end);
  buffer.reserve(file.tellg());
  file.seekg(0, std::ios::beg);
  buffer.assign((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

  return buffer;
}

void Library::reset() {
  _map.clear();
}

void Library::addFromManifestFile(const std::string& filename, const std::string& path) {
  using namespace rapidjson;

  LOG(INFO) << "Initializing shader library using manifest: \'" << path + filename << ".";
  std::string jsonStr = readFile(path + filename);
  RUNTIME_EX_ASSERT(!jsonStr.empty(), "Shader manifest json string is empty.");

  // TODO(scb): schema for validation
  Document manifest;
  RUNTIME_EX_ASSERT(!manifest.Parse(jsonStr.c_str()).HasParseError(),
                    "Error parsing shader manifest.");

  Value& sources = manifest["sources"];
  if (sources.IsArray()) {
    for (auto& source : sources.GetArray()) {
      Value& name = source["filename"];
      Value& file_path = source["file_path"];
      Value& internal_path = source["internal_path"];

      std::string internal_name(std::string(internal_path.GetString()) +
                                name.GetString());
      RUNTIME_EX_ASSERT(!contains(internal_name),
                        "Shader already exists in library: " + internal_name);

      std::string external_file(path + file_path.GetString() + "/" + name.GetString());
      std::string code = readFile(external_file);

      RUNTIME_EX_ASSERT(!code.empty(),
                        "Error reading shader file: \"" + external_file + "\".");

      _map[internal_name] = code;
    }
  }
}

void Library::add(const std::string& internal_name, const std::string& code) {
  RUNTIME_EX_ASSERT(!contains(internal_name),
                    "shader already exists in library: " + internal_name);
  _map[internal_name] = code;
}

bool Library::contains(const std::string& filename) const {
  return _map.find(filename) != _map.end();
}

const std::string& Library::get(const std::string& filename) const {
  auto itr = _map.find(filename);
  RUNTIME_EX_ASSERT(itr != _map.cend(),
                    "Failed to find shader " + filename + " in library.");
  return itr->second;
}

}  // namespace ShaderCompiler
}  // namespace GfxDriver
