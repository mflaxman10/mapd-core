#include "GfxDriver/Pipeline/PrimitiveAssembly.h"

#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"

namespace GfxDriver {

PrimitiveAssembly::~PrimitiveAssembly() {
  for (auto const& dependency : dependencies_) {
    dependency->removeDependent(this);
  }
}

void PrimitiveAssembly::addDependency(PrimitiveAssemblyDependency* dependency) {
  dependency->addDependent(this);
  dependencies_.insert(dependency);
}

void PrimitiveAssembly::removeDependency(PrimitiveAssemblyDependency* dependency) {
  dependencies_.erase(dependency);
}

}  // namespace GfxDriver
