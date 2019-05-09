#include "TShaderImpl.h"

#include "../RenderError.h"

#include <glslang/Include/intermediate.h>
#include <glslang/MachineIndependent/LiveTraverser.h>
#include <glslang/MachineIndependent/localintermediate.h>

#include <iostream>
#include <stack>
#include <utility>

#define DEBUG_REMAP 0

namespace GfxDriver {

namespace {

// Useful for both body and call node lists
using FunctionList = std::vector<glslang::TIntermAggregate*>;

// caller / callee pair
using FunctionCall = std::pair<glslang::TIntermAggregate*, glslang::TIntermAggregate*>;
using CallList = std::vector<FunctionCall>;

// maps param stripped strings to tree nodes (used for calls and bodies)
using NameToNodeMap = std::unordered_map<std::string, glslang::TIntermAggregate*>;

/**
 * FindFuncs AST visitor
 *  Builds a list of function calls (calling node and target node pointers).
 *  Builds a map from unmangled base function name to function node pointer.
 * */
class TFindFuncsVisitor : public glslang::TIntermTraverser {
 public:
  explicit TFindFuncsVisitor(CallList& callList, NameToNodeMap& funcMap)
      : TIntermTraverser(true, false, true, false)
      , _callList(callList)
      , _funcMap(funcMap) {}
  ~TFindFuncsVisitor() override {}

  bool visitAggregate(glslang::TVisit visit, glslang::TIntermAggregate* node) override {
    if (node->getOp() == glslang::EOpFunction) {
      if (visit == glslang::EvPreVisit) {
        // Node is the calling function definition aggregate
        _callerStack.push(node);
        // Capture the node name (minus param signature) in a map with the node
        // This allows lookup based on just the function name, but won't work if
        // we overload functions
        auto& signature = node->getName();
        std::string base_name(signature.substr(0, signature.find("(")).c_str());
        _funcMap[base_name] = node;
      } else if (visit == glslang::EvPostVisit) {
        // Traversal is leaving the caller function node
        CHECK(_callerStack.top() == node);
        _callerStack.pop();
      }
    }
    if (node->getOp() == glslang::EOpFunctionCall) {
      // ensure we're actually being called from something
      CHECK(!_callerStack.empty());
      // store the calling function node (eg main()) and the target node
      _callList.emplace_back(std::make_pair(_callerStack.top(), node));
    }
    return true;
  }

 protected:
  TFindFuncsVisitor() = delete;
  std::stack<glslang::TIntermAggregate*> _callerStack;
  CallList& _callList;
  NameToNodeMap& _funcMap;
};

std::tuple<CallList, NameToNodeMap> find_funcs(glslang::TIntermediate& interm) {
  CallList calls;
  NameToNodeMap funcMap;
  TFindFuncsVisitor it(calls, funcMap);
  interm.getTreeRoot()->traverse(&it);
#if DEBUG_REMAP
  std::cout << "Found definitions:" << std::endl;
  for (const auto& s : funcMap) {
    std::cout << " "
              << "[" << s.first << "]=" << s.second << std::endl;
  }
  std::cout << "Found calls:" << std::endl;
  for (const auto& c : calls) {
    std::cout << " " << c.first->getName() << " -> " << c.second->getName() << std::endl;
  }
#endif
  return std::make_tuple<CallList, NameToNodeMap>(std::move(calls), std::move(funcMap));
}

}  // namespace

void TShaderImpl::rebindCalls(const SubroutineMap& rebind_map) {
  SetThreadPoolAllocator(pool);

#if DEBUG_REMAP
  std::cout << "Input rebind map:" << std::endl;
  for (const auto& s : rebind_map) {
    std::cout << "[" << s.first << "]=" << s.second.first << std::endl;
  }
#endif

  // Find function definitions and calls
  auto bind_data = find_funcs(*intermediate);
  const auto& call_list = std::get<0>(bind_data);
  const auto& func_map = std::get<1>(bind_data);

#if DEBUG_REMAP
  std::cout << "Signature Map:" << std::endl;
  for (const auto& s : func_map) {
    std::cout << "[" << s.first << "]=" << s.second << std::endl;
  }
  std::cout << "Modifying calls:" << std::endl;
#endif

  // Iterate over calls in the IR and rebind them if they are in the map
  for (auto& call : call_list) {
    // Get function signature (includes mangled params)
    const auto& signature = call.second->getName();
    // Remove params and convert to std::string
    size_t paren_pos = signature.find("(");
    RUNTIME_EX_ASSERT(paren_pos != glslang::TString::npos,
                      "TShaderImpl failed to find function signature parenthesis");
    std::string base_name(signature.substr(0, paren_pos).c_str());
    RUNTIME_EX_ASSERT(base_name.size(), "TShaderImpl found 0 length call name");
    // Check if we need to rebind it
    auto it = rebind_map.find(base_name);
    if (it != rebind_map.end()) {
      // Get the base function name from the base->signature map
      const auto& target_name = it->second.first;
      auto func_itr = func_map.find(target_name);
      if (func_itr != func_map.end()) {
#if DEBUG_REMAP
        std::cout << "Rebinding: " << call.second->getName() << " to "
                  << func_itr->second->getName() << std::endl;
#endif
        // Retarget using the mangled signature from the symbol table
        // which we retrieve from the aggregate node
        call.second->setName(func_itr->second->getName());
        intermediate->addToCallGraph(
            *infoSink, call.first->getName(), call.second->getName());
      } else {
        // Check if it was required and error out
        RUNTIME_EX_ASSERT(
            !it->second.second,
            "TShaderImpl failed to rebind required function \'" + target_name + "\'");
#if DEBUG_REMAP
        std::cout << "Failed to find body: " << base_name << std::endl;
#endif
      }
    }
  }

  // We may want to track all the remappings, but for now just note that we did some
  // remapping.
  intermediate->addProcess("rebindCalls");
}

}  // namespace GfxDriver