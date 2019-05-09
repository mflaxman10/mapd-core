#include "ProjectionShader.h"
#include <boost/algorithm/string/join.hpp>

namespace QueryRenderer {

void ProjectionShader::addDefine(const std::string& name, const std::string& value) {
  defines_.push_back("#define " + name + " " + value);
}

void ProjectionShader::addUniform(const std::string& type, const std::string& name) {
  uniforms_.push_back(type + " " + name + ";");
}

void ProjectionShader::addFunctionArgument(const std::string& type,
                                           const std::string& name) {
  funcArgs_.push_back("in " + type + " " + name);
}

void ProjectionShader::setFunctionBody(const std::string& body) {
  body_ = body;
}

std::string ProjectionShader::getFunctionDeclaration(
    const std::string& funcName,
    const std::string& returnType) const {
  std::string ret;

  ret += returnType;
  ret += " ";
  ret += funcName;
  ret += "(";
  ret += boost::algorithm::join(funcArgs_, " ");

  ret += ")";

  return ret;
}

std::string ProjectionShader::getFunctionBody() const {
  return body_;
}

std::string ProjectionShader::getDecl(const bool enableSpirv) const {
  std::string ret;

  for (auto& defineStr : defines_) {
    ret += defineStr + "\n";
  }
  ret += "\n";

  // TODO(scb): Builder should handle UBO and tag
  if (uniforms_.size()) {
    if (enableSpirv) {
      ret += "layout(std140) uniform PROJECTION_UBO_TYPE_" + name_ + " {\n";
    } else {
      ret += "layout(std140) uniform PROJECTION_UBO_TYPE_<uniqueUboSuffix> {\n";
    }
    for (auto& uniformStr : uniforms_) {
      ret += "  " + uniformStr + "\n";
    }
    ret += "};\n";
  }

  return ret;
}

ProjectionShader::operator std::string() const {
  return "ProjectionShader(name: " + name_ + ")";
}

}  // namespace QueryRenderer
