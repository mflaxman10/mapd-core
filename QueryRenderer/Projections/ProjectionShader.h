#ifndef QUERYRENDERER_PROJECTIONS_PROJECTIONSHADER_H_
#define QUERYRENDERER_PROJECTIONS_PROJECTIONSHADER_H_

#include <string>
#include <vector>

namespace QueryRenderer {

class ProjectionShader {
 public:
  ProjectionShader(const std::string& name) : name_(name) {}
  ~ProjectionShader() {}

  void addDefine(const std::string& name, const std::string& value);
  void addUniform(const std::string& type, const std::string& name);
  void addFunctionArgument(const std::string& type, const std::string& name);
  void setFunctionBody(const std::string& body);

  std::string getFunctionDeclaration(const std::string& funcName,
                                     const std::string& returnType) const;
  std::string getFunctionBody() const;
  std::string getDecl(const bool enableSpirv) const;

  operator std::string() const;

 protected:
  std::string name_;

  std::vector<std::string> defines_;
  std::vector<std::string> uniforms_;
  std::vector<std::string> funcArgs_;
  std::string body_;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PROJECTIONS_PROJECTIONSHADER_H_
