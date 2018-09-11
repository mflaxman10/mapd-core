#include "GLIndexBuffer.h"

using namespace gl;

namespace Rendering {
namespace GL {
namespace Resources {

std::string to_string(const GLIndexBuffer::IndexType value) {
  switch (value) {
    case GLIndexBuffer::IndexType::UNSIGNED_SHORT:
      return "UNSIGNED_SHORT";
    case GLIndexBuffer::IndexType::UNSIGNED_INT:
      return "UNSIGNED_INT";
    default:
      CHECK(false) << "Unsupported index type " << static_cast<int>(value)
                   << ". Cannot convert it to a string.";
  }

  return "";
}

static uint32_t getIndexTypeSize(GLIndexBuffer::IndexType indexType) {
  switch (indexType) {
    case GLIndexBuffer::IndexType::UNSIGNED_SHORT:
      return 2;
    case GLIndexBuffer::IndexType::UNSIGNED_INT:
      return 4;
    default:
      CHECK(false) << "Unsupported index type " << static_cast<int>(indexType)
                   << ". Cannot get its size.";
  }
  return 0;
}

GLIndexBuffer::GLIndexBuffer(const RendererWkPtr& rendererPtr,
                             IndexType indexType,
                             BufferAccessType accessType,
                             BufferAccessFreq accessFreq)
    : GLBaseBuffer(rendererPtr,
                   GLResourceType::INDEX_BUFFER,
                   GLBufferType::INDEX_BUFFER,
                   GL_ELEMENT_ARRAY_BUFFER,
                   GL_ELEMENT_ARRAY_BUFFER_BINDING,
                   accessType,
                   accessFreq)
    , _indexType(indexType)
    , _numItems(0) {}

GLIndexBuffer::GLIndexBuffer(const RendererWkPtr& rendererPtr,
                             uint64_t numBytes,
                             IndexType indexType,
                             BufferAccessType accessType,
                             BufferAccessFreq accessFreq)
    : GLIndexBuffer(rendererPtr, indexType, accessType, accessFreq) {
  create(nullptr, numBytes);
}

GLIndexBuffer::GLIndexBuffer(const RendererWkPtr& rendererPtr,
                             const std::vector<uint16_t>& items,
                             BufferAccessType accessType,
                             BufferAccessFreq accessFreq)
    : GLIndexBuffer(rendererPtr, IndexType::UNSIGNED_SHORT, accessType, accessFreq) {
  create(items);
}

GLIndexBuffer::GLIndexBuffer(const RendererWkPtr& rendererPtr,
                             const std::vector<uint32_t>& items,
                             BufferAccessType accessType,
                             BufferAccessFreq accessFreq)
    : GLIndexBuffer(rendererPtr, IndexType::UNSIGNED_INT, accessType, accessFreq) {
  create(items);
}

GLIndexBuffer::~GLIndexBuffer() {
  cleanupResource();
}

void GLIndexBuffer::_makeEmpty() {
  _numItems = 0;
  GLBaseBuffer::_makeEmpty();
  GLVertexArrayResource::_cleanupResource();
}

uint32_t GLIndexBuffer::getIndexTypeByteSize() const {
  return getIndexTypeSize(_indexType);
}

void GLIndexBuffer::create(const void* data, uint64_t numBytes) {
  auto typesz = getIndexTypeByteSize();
  RUNTIME_EX_ASSERT(numBytes % typesz == 0,
                    "Cannot allocate an index buffer of type " + to_string(_indexType) +
                        " with " + std::to_string(numBytes) +
                        " bytes. The size of the buffer must be a multiple of " +
                        std::to_string(typesz));

  _markVertexArraysDirty();

  GLBaseBuffer::create(data, numBytes);

  _numItems = numBytes / typesz;
}

void GLIndexBuffer::create(const std::vector<uint16_t>& indices) {
  RUNTIME_EX_ASSERT(_indexType == IndexType::UNSIGNED_SHORT,
                    "Cannot set data of type " + to_string(IndexType::UNSIGNED_SHORT) +
                        " for an index buffer of type: " + to_string(_indexType) + ".");

  _markVertexArraysDirty();

  GLBaseBuffer::create(&indices[0], indices.size() * 2);
  _numItems = indices.size();
}

void GLIndexBuffer::create(const std::vector<uint32_t>& indices) {
  RUNTIME_EX_ASSERT(_indexType == IndexType::UNSIGNED_INT,
                    "Cannot set data of type " + to_string(IndexType::UNSIGNED_INT) +
                        " for an index buffer of type: " + to_string(_indexType) + ".");

  _markVertexArraysDirty();

  GLBaseBuffer::create(&indices[0], indices.size() * 4);
  _numItems = indices.size();
}

bool GLIndexBuffer::_doesVaoUseThisResource(const GLVertexArrayShPtr& vao) {
  CHECK(vao);
  return vao->usesIbo(this);
}

bool GLIndexBuffer::_doesVaoReferenceThisResource(const GLVertexArrayShPtr& vao) {
  CHECK(vao);
  return vao->hasIboReference(this);
}

void GLIndexBuffer::_setVaoDirtyFlag(GLVertexArrayShPtr& vao, const bool dirtyFlag) {
  CHECK(vao);
  vao->_setDirtyFlag(dirtyFlag);
}

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::GLIndexBuffer::IndexType value) {
  os << ::Rendering::GL::Resources::to_string(value);
  return os;
}
