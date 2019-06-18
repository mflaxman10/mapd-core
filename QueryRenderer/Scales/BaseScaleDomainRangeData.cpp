#include "BaseScaleDomainRangeData.h"
#include "BaseScale.h"

#include "../Data/QuerySourceDataTable.h"
#include "../Utils/StringUtils.h"

namespace QueryRenderer {

std::string BaseScaleDomainRangeData::validateArrayColsFromDataRef(
    const std::vector<std::string>& columnNames,
    const QuerySourceDataTable* sourcedDataPtr) {
  std::vector<std::string> arraycols;
  for (const auto& columnName : columnNames) {
    if (sourcedDataPtr->isVectorAttribute(columnName)) {
      arraycols.push_back(columnName);
    }
  }
  const auto arraycnt = arraycols.size();
  if (arraycnt > 1 || (arraycnt == 1 && columnNames.size() != 1)) {
    throw std::runtime_error(
        (arraycnt == 1
             ? "Data column " + arraycols[0] + " is an array column, but there are " +
                   std::to_string(columnNames.size()) +
                   " columns attempted to be retrieved from the " +
                   sourcedDataPtr->getName() + " data table."
             : to_string(arraycols) + " are all array columns.") +
        " When an array column is being referenced, it must be the only column.");
  }

  return (arraycnt ? arraycols[0] : "");
}

void BaseScaleDomainRangeData::_subscribeToDataEvent(
    const QueryDataTableShPtr& dataRefPtr) {
  // setup callbacks for data updates
  CHECK(_prntScale);
  CHECK_EQ(_dataRefSubscriptionId, RefCallbackId(0));
  auto dataJSONPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataRefPtr);
  CHECK(dataJSONPtr);
  auto cb = std::bind(&BaseScaleDomainRangeData::_dataRefUpdateCB,
                      this,
                      std::placeholders::_1,
                      std::placeholders::_2);
  _dataRefSubscriptionId = _ctx.subscribeToRefEvent(RefEventType::ALL, dataJSONPtr, cb);
  _dataRefPtr = dataRefPtr;
}

void BaseScaleDomainRangeData::_unsubscribeFromDataEvent() {
  if (_dataRefPtr && _dataRefSubscriptionId) {
    CHECK(_prntScale);
    auto dataJSONPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataRefPtr);
    CHECK(dataJSONPtr);
    _ctx.unsubscribeFromRefEvent(RefEventType::ALL, dataJSONPtr, _dataRefSubscriptionId);
    _dataRefSubscriptionId = 0;
  }
}

void BaseScaleDomainRangeData::_dataRefUpdateCB(RefEventType refEventType,
                                                const RefObjShPtr& refObjPtr) {
  CHECK(_prntScale);
  auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTable>(refObjPtr);
  CHECK(dataPtr);

  switch (refEventType) {
    case RefEventType::UPDATE:
      CHECK(dataPtr == _dataRefPtr);
    // pass thru to the REPLACE code
    case RefEventType::REPLACE: {
      if (_justUpdated) {
        return;
      }
      const auto dataobj_loc = _ctx.getJSONObj(_jsonPath);
      CHECK(dataobj_loc.isValid())
          << RapidJSONUtils::getPointerPath(dataobj_loc.getPathRef());
      bool sizeChanged, valsChanged;
      std::tie(sizeChanged, valsChanged) =
          _updateDataFromDataRef(_prntScale->getType(), dataobj_loc, dataPtr);
      ScaleDRChangedFlags changed_flags(ScaleDRChangedFlags::kNone);

      if (sizeChanged) {
        if (isDomain()) {
          changed_flags |= ScaleDRChangedFlags::kDomainSize;
        } else {
          changed_flags |= ScaleDRChangedFlags::kRangeSize;
        }
      }

      if (valsChanged) {
        if (isDomain()) {
          changed_flags |= ScaleDRChangedFlags::kDomainVals;
        } else {
          changed_flags |= ScaleDRChangedFlags::kRangeVals;
        }

        if (changed_flags != ScaleDRChangedFlags::kNone) {
          _prntScale->_setDRChangedFlags(static_cast<ScaleDRChangedFlags>(changed_flags));
        }

        // NOTE: not doing a vals changed validation here as that is currently being done
        // in the above _updateDataFromDataRef() call
      }
      _ctx.fireRefEvent(RefEventType::UPDATE, _prntScale);
      break;
    }
    case RefEventType::REMOVE:
      THROW_RUNTIME_EX(
          std::string(*this) + ": Error, data table " + refObjPtr->getName() +
          " has been removed but is still being referenced by this scale domain/range.")
      break;
    case RefEventType::ALL:
      CHECK(false);
      break;
  }
}

//
// Parsing and updates
//
JSONLocation BaseScaleDomainRangeData::getJSONLocation() {
  return JSONLocation(_ctx.getRenderSession(), nullptr, _jsonPath);
}

void BaseScaleDomainRangeData::updateJSONPath(const rapidjson::Pointer& objPath,
                                              const bool updating) {
  // _jsonPath should only be updated via this function
  _jsonPath = objPath.Append(_name.c_str(), _name.length());
  _justUpdated = updating;
}
void BaseScaleDomainRangeData::postJSONUpdate() {
  _justUpdated = false;
}
void BaseScaleDomainRangeData::markForDeletion() {
  _unsubscribeFromDataEvent();
}

}  // namespace QueryRenderer
