#ifndef QUERYRENDERER_SCALES_BASESCALEREF_H_
#define QUERYRENDERER_SCALES_BASESCALEREF_H_

#include "../Data/Types.h"
#include "../Marks/Types.h"
#include "../Types.h"
#include "Types.h"

#include <GfxDriver/Drivers/GL/Types.h>
#include <GfxDriver/ShaderCompiler/ShaderManager.h>

#include <unordered_set>

namespace QueryRenderer {

class AnyDataType;

class BaseScaleRef {
 public:
  BaseScaleRef(QueryRendererContext& ctx,
               const ScaleShPtr& scalePtr,
               BaseRenderProperty* rndrProp);

  virtual ~BaseScaleRef() {}

  std::string getName() const;
  const std::string& getNameRef();

  ScaleShPtr getScalePtr() { return _scalePtr; }

  virtual QueryDataType getDomainDataType() const = 0;
  virtual QueryDataType getRangeDataType() const = 0;

  virtual const ::GfxDriver::GL::TypeGLShPtr& getDomainTypeGL();
  virtual const ::GfxDriver::GL::TypeGLShPtr& getRangeTypeGL();

  // GLSL support
  // used by BaseMark to handle writing property types and mangled
  // scale functions.
  // TODO(scb): possibly move the ScaleRef handling code in BaseMark
  // into either the Scale or ScaleRef (Scale would actually be the more
  // consistent location. Most of these functions could then be made
  // private
  std::string getDomainGLSLTypeName(const std::string& extraSuffix);
  std::string getRangeGLSLTypeName(const std::string& extraSuffix);
  std::string getScaleGLSLFuncName(const std::string& extraSuffix);

  virtual const ::GfxDriver::GL::TypeGLShPtr& getDomainTypeGL() const = 0;
  virtual const ::GfxDriver::GL::TypeGLShPtr& getRangeTypeGL() const = 0;

  virtual std::string getGLSLCode(const std::string& extraSuffix) const = 0;

  virtual void bindUniforms(::GfxDriver::GL::GLShader& shader,
                            const std::string& extraSuffix) = 0;

  void buildSubroutineBindings(::GfxDriver::ShaderManager::Builder& builder,
                               const std::string& extraSuffix);

  // Get the active Domain and Range data objects. When type coercion is
  // in effect this will be the converted data, otherwise returns the
  // original data objects from BaseScale.
  virtual BaseScaleDomainRangeData* getDomainData() = 0;
  virtual BaseScaleDomainRangeData* getRangeData() = 0;

  // Get the Pct accumulation category types. Currently returns nullptr if
  // no override is in effect (FIXME(scb))
  const AnyDataType* getPctCatValPtr() const;
  const AnyDataType* getPctMarginValPtr() const;

  virtual void updateScaleRef(const ScaleShPtr& scalePtr) = 0;

  const std::unordered_set<QueryDataTableShPtr> getDataRefs() const;

  AccumulatorType getAccumulatorType() const;
  bool hasAccumulator() const;

  // logging
  virtual operator std::string() const = 0;

 protected:
  void _verifyScalePointer() const;

  std::string _printInfo() const;

  const QueryDataTableShPtr& _getDataTablePtr();
  std::string _getDataColumnName();
  std::string _getRndrPropName();

  void _initScalePtr(const ScaleDomainRangeDataShPtr& domainDataPtr,
                     const ScaleDomainRangeDataShPtr& rangeDataPtr);
  void _deleteScalePtr();

  QueryRendererContext& _ctx;
  ScaleShPtr _scalePtr;

  std::unique_ptr<AnyDataType> _pctCatValPtr;
  std::unique_ptr<AnyDataType> _pctMarginValPtr;

 private:
  BaseRenderProperty* _rndrPropPtr;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_BASESCALEREF_H_
