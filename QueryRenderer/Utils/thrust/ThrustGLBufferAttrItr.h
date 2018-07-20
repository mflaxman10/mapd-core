#ifndef QUERYRENDERER_THRUST_GLBUFFERATTRITR_H_
#define QUERYRENDERER_THRUST_GLBUFFERATTRITR_H_

#include <Rendering/Renderer/GL/Resources/GLLayoutBuffer.h>

#include <thrust/device_ptr.h>

namespace QueryRenderer {
namespace thrust {

template <typename, int>
class vbo_column_iterator;

template <typename T, int numElems = 1>
struct vbo_column_iterator_base {
  typedef typename ::thrust::device_ptr<T> TypedIterator;
  typedef typename ::thrust::iterator_value<TypedIterator>::type Value;
  typedef typename ::thrust::iterator_system<TypedIterator>::type System;
  typedef typename ::thrust::iterator_traversal<TypedIterator>::type traversal;
  typedef typename ::thrust::iterator_reference<TypedIterator>::type reference;
  typedef std::ptrdiff_t difference_type;

  typedef ::thrust::iterator_facade<vbo_column_iterator<T, numElems>,
                                    Value,
                                    System,
                                    traversal,
                                    reference,
                                    std::ptrdiff_t>
      type;
};  // end vbo_column_iterator_base

template <typename T, int numElems = 1>
class vbo_column_iterator : public vbo_column_iterator_base<T, numElems>::type {
 public:
  __host__ __device__ vbo_column_iterator() {}

  __host__ __device__ explicit vbo_column_iterator(::thrust::device_ptr<T> const& iter)
      : m_iterator(iter) {}

  vbo_column_iterator(const ::thrust::device_ptr<int8_t>& first,
                      const std::ptrdiff_t offset,
                      const std::ptrdiff_t stride)
      : m_iterator(), m_stride(stride) {
    int8_t* byteptr = ::thrust::raw_pointer_cast(first + offset);
    m_iterator = ::thrust::device_pointer_cast(reinterpret_cast<T*>(byteptr));
  }

 protected:
  typedef typename vbo_column_iterator_base<T, numElems>::type super_t;

 private:
  // __thrust_exec_check_disable__
  __host__ __device__ typename super_t::reference dereference() const {
    return *m_iterator;
  }

  // __thrust_exec_check_disable__
  template <typename TT, int NE>
  __host__ __device__ bool equal(vbo_column_iterator<TT, NE> const& x) const {
    return m_iterator == x.m_iterator && m_stride == x.m_stride;
  }

  // __thrust_exec_check_disable__
  __host__ __device__ void increment() {
    T* typeptr = ::thrust::raw_pointer_cast(m_iterator);
    auto byteptr =
        ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(typeptr)) + m_stride;
    int8_t* bytetypeptr = ::thrust::raw_pointer_cast(byteptr);
    m_iterator = ::thrust::device_pointer_cast(reinterpret_cast<T*>(bytetypeptr));
  }

  // __thrust_exec_check_disable__
  __host__ __device__ void decrement() {
    T* typeptr = ::thrust::raw_pointer_cast(m_iterator);
    auto byteptr =
        ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(typeptr)) - m_stride;
    int8_t* bytetypeptr = ::thrust::raw_pointer_cast(byteptr);
    m_iterator = ::thrust::device_pointer_cast(reinterpret_cast<T*>(bytetypeptr));
  }

  // __thrust_exec_check_disable__
  __host__ __device__ void advance(typename super_t::difference_type n) {
    T* typeptr = ::thrust::raw_pointer_cast(m_iterator);
    auto byteptr =
        ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(typeptr)) + m_stride * n;
    int8_t* bytetypeptr = ::thrust::raw_pointer_cast(byteptr);
    m_iterator = ::thrust::device_pointer_cast(reinterpret_cast<T*>(bytetypeptr));
  }

  // __thrust_exec_check_disable__
  // template<typename TT, int NE>
  __host__ __device__ typename super_t::difference_type distance_to(
      vbo_column_iterator<T, numElems> const& y) const {
    T* theirtypeptr = ::thrust::raw_pointer_cast(y.m_iterator);
    auto theirbyteptr =
        ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(theirtypeptr));

    T* ourtypeptr = ::thrust::raw_pointer_cast(m_iterator);
    auto ourbyteptr =
        ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(ourtypeptr));

    return (theirbyteptr - ourbyteptr) / m_stride;
  }

 private:
  friend class ::thrust::iterator_core_access;

  ::thrust::device_ptr<T> m_iterator;
  typename super_t::difference_type m_stride;
};  // end vbo_column_iterator

template <typename T, int numElems = 1>
class ThrustVboColumn {
 public:
  typedef typename ::thrust::device_ptr<int8_t> Iterator;
  typedef std::ptrdiff_t difference_type;
  typedef vbo_column_iterator<T, numElems> VboColIterator;

  ThrustVboColumn(const Iterator& first,
                  const difference_type offset,
                  const difference_type stride,
                  const size_t numverts)
      : first(first), offset(offset), stride(stride), numverts(numverts) {}

  VboColIterator begin(void) const { return VboColIterator(first, offset, stride); }

  VboColIterator end(void) const {
    // TODO(croot): this is wrong, I should pass in number of vertices in vbo
    return VboColIterator(first, offset, stride) + numverts;
  }

 protected:
  Iterator first;
  difference_type offset;
  difference_type stride;
  const size_t numverts;
};

template <typename T, int numElems = 1>
std::shared_ptr<ThrustVboColumn<T, numElems>> getThrustVboColumn(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const std::string& attrName,
    const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  const auto& propInfo = dataLayout->getAttributeInfo(attrName);
  int offset(0), stride(0);
  switch (dataLayout->getLayoutType()) {
    case ::Rendering::GL::Resources::GLBufferLayoutType::INTERLEAVED:
      offset = propInfo.offset;
      stride = dataLayout->getNumBytesPerItem();
      break;
    default:
      throw std::runtime_error(
          "Cannot build a thrust vbo column iterator from layout of type " +
          ::Rendering::GL::Resources::to_string(dataLayout->getLayoutType()));
  }
  const auto numverts = numbytes / dataLayout->getNumBytesPerItem();
  return std::make_shared<ThrustVboColumn<T, numElems>>(
      thrustDataPtr, offset, stride, numverts);
}

template <typename T, int numElems = 1>
std::shared_ptr<ThrustVboColumn<T, numElems>> getThrustVboColumnNumRows(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numRows,
    const std::string& attrName,
    const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  const auto& propInfo = dataLayout->getAttributeInfo(attrName);
  int offset(0), stride(0);
  switch (dataLayout->getLayoutType()) {
    case ::Rendering::GL::Resources::GLBufferLayoutType::INTERLEAVED:
      offset = propInfo.offset;
      stride = dataLayout->getNumBytesPerItem();
      break;
    default:
      throw std::runtime_error(
          "Cannot build a thrust vbo column iterator from layout of type " +
          ::Rendering::GL::Resources::to_string(dataLayout->getLayoutType()));
  }
  return std::make_shared<ThrustVboColumn<T, numElems>>(
      thrustDataPtr, offset, stride, numRows);
}

}  // namespace thrust
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRUST_GLBUFFERATTRITR_H_
