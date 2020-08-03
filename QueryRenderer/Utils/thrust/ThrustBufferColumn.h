#pragma once

#include <thrust/device_ptr.h>

#include "GfxDriver/Resources/LayoutBuffer.h"

namespace QueryRenderer {

template <typename, int>
class ThrustBufferColumnIterator;

template <typename T, int numElems = 1>
struct ThrustBufferColumnIteratorBase {
  typedef typename ::thrust::device_ptr<T> TypedIterator;
  typedef typename ::thrust::iterator_value<TypedIterator>::type Value;
  typedef typename ::thrust::iterator_system<TypedIterator>::type System;
  typedef typename ::thrust::iterator_traversal<TypedIterator>::type Traversal;
  typedef typename ::thrust::iterator_reference<TypedIterator>::type Reference;
  typedef std::ptrdiff_t DifferenceType;

  typedef ::thrust::iterator_facade<ThrustBufferColumnIterator<T, numElems>,
                                    Value,
                                    System,
                                    Traversal,
                                    Reference,
                                    std::ptrdiff_t>
      type;
};

template <typename T, int numElems = 1>
class ThrustBufferColumnIterator
    : public ThrustBufferColumnIteratorBase<T, numElems>::type {
 public:
  __host__ __device__ ThrustBufferColumnIterator() {}

  __host__ __device__ explicit ThrustBufferColumnIterator(
      ::thrust::device_ptr<T> const& iter)
      : m_iterator_(iter) {}

  ThrustBufferColumnIterator(const ::thrust::device_ptr<int8_t>& first,
                             const std::ptrdiff_t offset,
                             const std::ptrdiff_t stride)
      : m_iterator_(), m_stride_(stride) {
    int8_t* byte_ptr = ::thrust::raw_pointer_cast(first + offset);
    m_iterator_ = ::thrust::device_pointer_cast(reinterpret_cast<T*>(byte_ptr));
  }

 protected:
  typedef typename ThrustBufferColumnIteratorBase<T, numElems>::type super_t;

 private:
  // __thrust_exec_check_disable__
  __host__ __device__ typename super_t::reference dereference() const {
    return *m_iterator_;
  }

  // __thrust_exec_check_disable__
  template <typename TT, int NE>
  __host__ __device__ bool equal(ThrustBufferColumnIterator<TT, NE> const& x) const {
    return m_iterator_ == x.m_iterator_ && m_stride_ == x.m_stride_;
  }

  // __thrust_exec_check_disable__
  __host__ __device__ void increment() {
    T* type_ptr = ::thrust::raw_pointer_cast(m_iterator_);
    auto byte_ptr =
        ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(type_ptr)) + m_stride_;
    int8_t* byte_type_ptr = ::thrust::raw_pointer_cast(byte_ptr);
    m_iterator_ = ::thrust::device_pointer_cast(reinterpret_cast<T*>(byte_type_ptr));
  }

  // __thrust_exec_check_disable__
  __host__ __device__ void decrement() {
    T* type_ptr = ::thrust::raw_pointer_cast(m_iterator_);
    auto byte_ptr =
        ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(type_ptr)) - m_stride_;
    int8_t* byte_type_ptr = ::thrust::raw_pointer_cast(byte_ptr);
    m_iterator_ = ::thrust::device_pointer_cast(reinterpret_cast<T*>(byte_type_ptr));
  }

  // __thrust_exec_check_disable__
  __host__ __device__ void advance(typename super_t::difference_type n) {
    T* type_ptr = ::thrust::raw_pointer_cast(m_iterator_);
    auto byte_ptr = ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(type_ptr)) +
                    m_stride_ * n;
    int8_t* byte_type_ptr = ::thrust::raw_pointer_cast(byte_ptr);
    m_iterator_ = ::thrust::device_pointer_cast(reinterpret_cast<T*>(byte_type_ptr));
  }

  // __thrust_exec_check_disable__
  __host__ __device__ typename super_t::difference_type distance_to(
      ThrustBufferColumnIterator<T, numElems> const& y) const {
    T* their_type_ptr = ::thrust::raw_pointer_cast(y.m_iterator_);
    auto their_byte_ptr =
        ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(their_type_ptr));

    T* our_type_ptr = ::thrust::raw_pointer_cast(m_iterator_);
    auto our_byte_ptr =
        ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(our_type_ptr));

    return (their_byte_ptr - our_byte_ptr) / m_stride_;
  }

 private:
  friend class ::thrust::iterator_core_access;

  ::thrust::device_ptr<T> m_iterator_;
  typename super_t::difference_type m_stride_;
};

template <typename T, int numElems = 1>
class ThrustBufferColumn {
 public:
  typedef typename ::thrust::device_ptr<int8_t> Iterator;
  typedef std::ptrdiff_t DifferenceType;
  typedef ThrustBufferColumnIterator<T, numElems> ColumnIterator;

  ThrustBufferColumn(const Iterator& first,
                     const DifferenceType offset,
                     const DifferenceType stride,
                     const size_t num_verts)
      : first_(first), offset_(offset), stride_(stride), num_verts_(num_verts) {}

  ColumnIterator begin(void) const { return ColumnIterator(first_, offset_, stride_); }

  ColumnIterator end(void) const {
    return ColumnIterator(first_, offset_, stride_) + num_verts_;
  }

 protected:
  Iterator first_;
  DifferenceType offset_;
  DifferenceType stride_;
  const size_t num_verts_;
};

template <typename T, int numElems = 1>
std::shared_ptr<ThrustBufferColumn<T, numElems>> createThrustBufferColumn(
    const ::thrust::device_ptr<int8_t>& thrust_data_ptr,
    const uint64_t num_bytes,
    const std::string& attr_name,
    const gfx::BufferLayoutShPtr& data_layout) {
  const auto& layout_attr_info = data_layout->getAttributeInfo(attr_name);
  int offset(0), stride(0);
  switch (data_layout->getLayoutType()) {
    case gfx::BufferLayoutType::kInterleaved:
      offset = layout_attr_info.offset;
      stride = data_layout->getNumBytesPerItem();
      break;
    default:
      throw std::runtime_error(
          "Cannot build a thrust vbo column iterator from layout of type " +
          gfx::to_string(data_layout->getLayoutType()));
  }
  const auto num_verts = num_bytes / data_layout->getNumBytesPerItem();
  return std::make_shared<ThrustBufferColumn<T, numElems>>(
      thrust_data_ptr, offset, stride, num_verts);
}

}  // namespace QueryRenderer
