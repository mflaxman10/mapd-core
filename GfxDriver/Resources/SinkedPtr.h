/*
 * @file   SinkedPtr.h
 * @author Steve Blackmon <steve.blackmon@omnisci.com>
 * @brief  Unique and shared pointer wrapper that requires using a sink
 * @description Unique Graphics resources require complex lifetime management that
 *              goes beyond standard memory objects, including host / device
 *              synchronization. This requires creation and destruction to be
 *              carefully managed at a system level. To help prevent leaks,
 *              leverage unique_ptr and shared_ptr with a custom deleter. The
 *              deleter uses a private "cookie" only accessible by the
 *              SINK, which can "unlock" the pointer to allow it to be deleted.
 *              Failure to use the proper sink function will cause trigger a CHECK
 *
 *              Along with the Deleter functor, there are alias templates for
 *              unique_ptr and shared_ptr, along with a set of make_sinked_ptr
 *              helper functions to simplify construction and improve exception
 *              safety.
 */
#pragma once

#include <memory>
#include <type_traits>

#include "Logger/Logger.h"

#ifndef __CUDACC__
#include "Shared/type_name_to_string.h"
#endif

namespace gfx {

template <typename T, typename SINK>
struct SinkedDeleter {
  SinkedDeleter() = default;
  void operator()(T* r) {
    // The deleter must be default constructible for sinked_ptr to work with
    // standard containers
    static_assert(std::is_default_constructible<SinkedDeleter<T*, SINK>>::value,
                  "SinkedDeleter must be default constructible");

#ifndef __CUDACC__
    LOG_IF(ERROR, allow_delete_ == false)
        << " sinked_ptr leak! " << type_name<T>() << " must be destroyed using "
        << type_name<SINK>() << " sink";
#else
    CHECK(allow_delete_);
#endif
  }

 private:
  bool allow_delete_{false};
  friend SINK;
};

template <typename T, typename SINK>
using sinked_ptr = std::unique_ptr<T, SinkedDeleter<T, SINK>>;

// shared_sinked_ptrs should only be constructed by converting a sinked_ptr
// As with any shared_ptr, the Deleter will be handled automatically so it doesn't
// need to be respecified
template <typename T>
using shared_sinked_ptr = std::shared_ptr<T>;

//
// make_sinked_ptr helpers
//

// Construct a new object forwarding ctor arguments to new. Usage is intended for wrapped
// types that add meta information to more generic types
template <typename T, typename CREATE_TYPE, typename SINK, typename... ARGS>
inline auto make_sinked_ptr(ARGS&&... args) {
  return sinked_ptr<T, SINK>(new CREATE_TYPE(std::forward<ARGS>(args)...));
}

// Wrap a constructed type in a sinked_ptr of the same type (will deduce
// T from the passed pointer's type)
template <typename T, typename SINK>
inline auto make_sinked_ptr(T* t) {
  SinkedDeleter<T, SINK> del;
  return sinked_ptr<T, SINK>(t, del);
}

// Wrap a constructed type of BASE type in sinked_ptr of T type with
// automatic static_casting. Requires explicit T type declaration
template <typename T, typename BASE, typename SINK>
inline auto make_sinked_ptr(BASE* r) {
  SinkedDeleter<T, SINK> del;
  return sinked_ptr<T, SINK>(static_cast<T*>(r), del);
}

//
// make_shared_sinked_ptr helpers
//
template <typename T, typename SINK>
auto make_shared_sinked_ptr(sinked_ptr<T, SINK>&& p) {
  // shared_ptr's constructor will handle the deleter for us, but check the typeid
  // for safety
  CHECK(typeid(p.get_deleter()) == typeid(SinkedDeleter<T, SINK>));
  return shared_sinked_ptr<T>(std::move(p));
}

}  // namespace gfx
