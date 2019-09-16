#include "GfxDriver/Pipeline/PrimitiveAssembly.h"

#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"

namespace GfxDriver {

PrimitiveAssembly::~PrimitiveAssembly() {
  for (auto const& dep_ptr : dependency_ptrs_) {
    dep_ptr->removeDependent(this);
  }
}

void PrimitiveAssembly::addDependency(PrimitiveAssemblyDependency* dep_ptr) {
  dep_ptr->addDependent(this);
  dependency_ptrs_.insert(dep_ptr);
}

void PrimitiveAssembly::removeDependency(PrimitiveAssemblyDependency* dep_ptr) {
  dependency_ptrs_.erase(dep_ptr);
}

}  // namespace GfxDriver
