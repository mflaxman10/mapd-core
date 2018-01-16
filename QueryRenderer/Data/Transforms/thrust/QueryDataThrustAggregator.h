#ifndef QUERYRENDERER_THRUST_QUERYDATATHRUSTITERATOR_H_
#define QUERYRENDERER_THRUST_QUERYDATATHRUSTITERATOR_H_

#include "../../../Utils/AnyDataType.h"
#include <Rendering/Renderer/GL/Resources/Types.h>
#include <thrust/device_ptr.h>

namespace QueryRenderer {
namespace thrust {

AnyDataType getColumnCount(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                           const size_t numbytes,
                           const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                           const std::shared_ptr<int64_t>& invalidkey,
                           const std::string& columnName,
                           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout);

AnyDataType getColumnValidCount(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                const size_t numbytes,
                                const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                const std::shared_ptr<int64_t>& invalidkey,
                                const std::string& columnName,
                                const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout);

AnyDataType getColumnMissingCount(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                  const size_t numbytes,
                                  const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                  const std::shared_ptr<int64_t>& invalidkey,
                                  const std::string& columnName,
                                  const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout);

AnyDataType getColumnMinimum(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                             const size_t numbytes,
                             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                             const std::shared_ptr<int64_t>& invalidkey,
                             const std::string& columnName,
                             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout);

AnyDataType getColumnMaximum(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                             const size_t numbytes,
                             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                             const std::shared_ptr<int64_t>& invalidkey,
                             const std::string& columnName,
                             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout);

AnyDataType getColumnSum(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                         const size_t numbytes,
                         const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                         const std::shared_ptr<int64_t>& invalidkey,
                         const std::string& columnName,
                         const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout);

AnyDataType getColumnSqDiffSum(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                               const size_t numbytes,
                               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                               const std::shared_ptr<int64_t>& invalidkey,
                               const std::string& columnName,
                               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                               const AnyDataType& mean);

}  // namespace thrust
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRUST_QUERYDATATHRUSTITERATOR_H_
