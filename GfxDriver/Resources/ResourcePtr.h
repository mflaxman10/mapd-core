/*
 * @file   ResourcePtr.h
 * @author Steve Blackmon <steve.blackmon@omnisci.com>
 * @brief  Specialization of sinked_ptr to use ResourceManager as sink
 */
#pragma once

#include <memory>
#include <type_traits>

#include "GfxDriver/Resources/SinkedPtr.h"
#include "GfxDriver/Resources/Types.h"
#include "Logger/Logger.h"

namespace gfx {

class ResourceManager;

template <typename RESOURCE_TYPE>
using resource_ptr = sinked_ptr<RESOURCE_TYPE, ResourceManager>;

// shared_resource_ptrs should only be constructed by converting a resource_ptr
template <typename RESOURCE_TYPE>
using shared_resource_ptr = std::shared_ptr<RESOURCE_TYPE>;

//
// make_resource_ptr helpers
//

// Construct a new object forwarding ctor arguments to new. Usage is intended for wrapped
// resource types that add meta information to more generic types (e.g. BufferWrapper and
// Buffer)
template <typename RESOURCE_TYPE, typename CREATE_TYPE, typename... ARGS>
inline auto make_resource_ptr(ARGS&&... args) {
  return make_sinked_ptr<RESOURCE_TYPE, CREATE_TYPE, ResourceManager>(
      std::forward<ARGS>(args)...);
}

// Wrap a constructed resource in a resource_ptr of the same type (will deduce
// RESOURCE_TYPE from the passed pointer's type)
template <typename RESOURCE_TYPE>
inline auto make_resource_ptr(RESOURCE_TYPE* r) {
  return make_sinked_ptr<RESOURCE_TYPE, ResourceManager>(r);
}

// Wrap a constructed resource of BASE type in resource_ptr of RESOURCE type with
// automatic static_casting. Requires explicit RESOURCE_TYPE declaration
template <typename RESOURCE_TYPE, typename RESOURCE_BASE>
inline auto make_resource_ptr(RESOURCE_BASE* r) {
  return make_sinked_ptr<RESOURCE_TYPE, RESOURCE_BASE, ResourceManager>(r);
}

//
// make_shared_resource_ptr helpers
//
template <typename RESOURCE_TYPE>
auto make_shared_resource_ptr(resource_ptr<RESOURCE_TYPE>&& p) {
  // shared_ptr's constructor will handle the deleter for us, but check the typeid
  // for safety
  CHECK(typeid(p.get_deleter()) == typeid(SinkedDeleter<RESOURCE_TYPE, ResourceManager>));
  return shared_resource_ptr<RESOURCE_TYPE>(std::move(p));
};

}  // namespace gfx
