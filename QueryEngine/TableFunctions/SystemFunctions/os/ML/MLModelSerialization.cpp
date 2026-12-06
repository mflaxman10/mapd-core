/*
 * Copyright 2026 HEAVY.AI, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "QueryEngine/TableFunctions/SystemFunctions/os/ML/MLModelSerialization.h"
#include "QueryEngine/TableFunctions/SystemFunctions/os/ML/MLModel.h"

#include <cstring>
#include <stdexcept>
#include <vector>

#include "Shared/base64.h"

#ifdef HAVE_ONEDAL
#include "daal.h"
#include "oneapi/dal/detail/archives.hpp"
#include "oneapi/dal/detail/serialization.hpp"
#endif

namespace ml_model_serialization {

namespace {

constexpr char kMagic[8] = {'H', 'D', 'B', 'M', 'L', '0', '0', '1'};

// RANDOM_FOREST_REG payload backend tags: the oneDAL classic and oneAPI
// implementations are different C++ types behind the same MLModelType.
constexpr uint32_t kRfBackendClassicDaal = 1;
constexpr uint32_t kRfBackendOneApi = 2;

class BinWriter {
 public:
  void put_u64(const uint64_t v) { append(&v, sizeof(v)); }
  void put_i32(const int32_t v) { append(&v, sizeof(v)); }
  void put_u32(const uint32_t v) { append(&v, sizeof(v)); }
  void put_f64(const double v) { append(&v, sizeof(v)); }

  void put_raw(const void* data, const size_t n) { append(data, n); }

  void put_str(const std::string& s) {
    put_u64(s.size());
    append(s.data(), s.size());
  }

  void put_dvec(const std::vector<double>& v) {
    put_u64(v.size());
    if (!v.empty()) {
      append(v.data(), v.size() * sizeof(double));
    }
  }

  const std::string& buf() const { return buf_; }

 private:
  void append(const void* data, const size_t n) {
    buf_.append(reinterpret_cast<const char*>(data), n);
  }

  std::string buf_;
};

class BinReader {
 public:
  BinReader(const char* data, const size_t size) : data_(data), size_(size) {}

  uint64_t get_u64() {
    uint64_t v;
    read(&v, sizeof(v));
    return v;
  }
  int32_t get_i32() {
    int32_t v;
    read(&v, sizeof(v));
    return v;
  }
  uint32_t get_u32() {
    uint32_t v;
    read(&v, sizeof(v));
    return v;
  }
  double get_f64() {
    double v;
    read(&v, sizeof(v));
    return v;
  }

  std::string get_str() {
    const auto n = get_u64();
    const char* p = get_bytes(static_cast<size_t>(n));
    return std::string(p, static_cast<size_t>(n));
  }

  std::vector<double> get_dvec() {
    const auto n = get_u64();
    std::vector<double> v(static_cast<size_t>(n));
    if (n) {
      read(v.data(), static_cast<size_t>(n) * sizeof(double));
    }
    return v;
  }

  const char* get_bytes(const size_t n) {
    if (pos_ + n > size_) {
      throw std::runtime_error("Corrupt model blob: unexpected end of data.");
    }
    const char* p = data_ + pos_;
    pos_ += n;
    return p;
  }

 private:
  void read(void* dst, const size_t n) {
    memcpy(dst, get_bytes(n), n);
  }

  const char* data_;
  const size_t size_;
  size_t pos_{0};
};

std::string cat_keys_to_blob(
    const std::vector<std::vector<std::string>>& cat_feature_keys) {
  BinWriter w;
  w.put_u64(cat_feature_keys.size());
  for (const auto& keys : cat_feature_keys) {
    w.put_u64(keys.size());
    for (const auto& key : keys) {
      w.put_str(key);
    }
  }
  return w.buf();
}

std::vector<std::vector<std::string>> cat_keys_from_blob(
    const char* data,
    const size_t size) {
  BinReader r(data, size);
  std::vector<std::vector<std::string>> cat_feature_keys(
      static_cast<size_t>(r.get_u64()));
  for (auto& keys : cat_feature_keys) {
    keys.resize(static_cast<size_t>(r.get_u64()));
    for (auto& key : keys) {
      key = r.get_str();
    }
  }
  return cat_feature_keys;
}

#ifdef HAVE_ONEDAL

template <typename ModelT>
std::string daal_model_to_bytes(daal::services::SharedPtr<ModelT> model_ptr) {
  daal::data_management::InputDataArchive arch;
  arch.setSharedPtrObj(model_ptr);
  const size_t n = arch.getSizeOfArchive();
  std::string out(n, '\0');
  arch.copyArchiveToArray(reinterpret_cast<daal::byte*>(&out[0]), n);
  return out;
}

template <typename ModelT>
daal::services::SharedPtr<ModelT> daal_model_from_bytes(const char* data,
                                                        const size_t size) {
  daal::data_management::OutputDataArchive arch(
      reinterpret_cast<daal::byte*>(const_cast<char*>(data)), size);
  daal::services::SharedPtr<ModelT> model_ptr;
  arch.setSharedPtrObj(model_ptr);
  if (!model_ptr) {
    throw std::runtime_error("Failed to deserialize oneDAL model archive.");
  }
  return model_ptr;
}

#endif  // HAVE_ONEDAL

std::string write_payload(const AbstractMLModel& model) {
  BinWriter w;
  switch (model.getModelType()) {
    case MLModelType::LINEAR_REG: {
      const auto& m = static_cast<const LinearRegressionModel&>(model);
      w.put_dvec(m.getCoefs());
      break;
    }
    case MLModelType::PCA: {
      const auto& m = static_cast<const PcaModel&>(model);
      w.put_dvec(m.getColumnMeans());
      w.put_dvec(m.getColumnStdDevs());
      const auto& eigenvectors = m.getEigenvectors();
      w.put_u64(eigenvectors.size());
      for (const auto& eigenvector : eigenvectors) {
        w.put_dvec(eigenvector);
      }
      w.put_dvec(m.getEigenvalues());
      break;
    }
#ifdef HAVE_ONEDAL
    case MLModelType::DECISION_TREE_REG: {
      const auto& m = dynamic_cast<const DecisionTreeRegressionModel&>(model);
      const auto bytes = daal_model_to_bytes(m.getModelPtr());
      w.put_u64(bytes.size());
      w.put_raw(bytes.data(), bytes.size());
      break;
    }
    case MLModelType::GBT_REG: {
      const auto& m = dynamic_cast<const GbtRegressionModel&>(model);
      const auto bytes = daal_model_to_bytes(m.getModelPtr());
      w.put_u64(bytes.size());
      w.put_raw(bytes.data(), bytes.size());
      break;
    }
    case MLModelType::RANDOM_FOREST_REG: {
      const auto* classic_rf =
          dynamic_cast<const RandomForestRegressionModel*>(&model);
      if (classic_rf) {
        w.put_u32(kRfBackendClassicDaal);
        const auto bytes = daal_model_to_bytes(classic_rf->getModelPtr());
        // var_importance/oob trail the archive, so frame its length
        w.put_u64(bytes.size());
        w.put_raw(bytes.data(), bytes.size());
        w.put_dvec(classic_rf->getVariableImportanceScores());
        w.put_f64(classic_rf->getOutOfBagError());
        break;
      }
      const auto& m =
          dynamic_cast<const OneAPIRandomForestRegressionModel&>(model);
      w.put_u32(kRfBackendOneApi);
      w.put_u64(static_cast<uint64_t>(m.getNumFeatures()));
      oneapi::dal::detail::binary_output_archive ar;
      oneapi::dal::detail::serialize(*m.getModel(), ar);
      const auto bytes = ar.to_array();
      w.put_u64(bytes.get_count());
      w.put_raw(bytes.get_data(), bytes.get_count());
      w.put_dvec(m.getVariableImportanceScores());
      w.put_f64(m.getOutOfBagError());
      break;
    }
#endif  // HAVE_ONEDAL
    default:
      throw std::runtime_error(
          "Model serialization is not supported for model type " +
          model.getModelTypeString() + ".");
  }
  return w.buf();
}

std::shared_ptr<AbstractMLModel> read_payload(
    const MLModelType model_type,
    const std::string& metadata,
    const std::vector<std::vector<std::string>>& cat_feature_keys,
    const char* payload,
    const size_t payload_size) {
  BinReader r(payload, payload_size);
  switch (model_type) {
    case MLModelType::LINEAR_REG: {
      return std::make_shared<LinearRegressionModel>(
          r.get_dvec(), metadata, cat_feature_keys);
    }
    case MLModelType::PCA: {
      const auto col_means = r.get_dvec();
      const auto col_std_devs = r.get_dvec();
      std::vector<std::vector<double>> eigenvectors(
          static_cast<size_t>(r.get_u64()));
      for (auto& eigenvector : eigenvectors) {
        eigenvector = r.get_dvec();
      }
      const auto eigenvalues = r.get_dvec();
      return std::make_shared<PcaModel>(
          col_means, col_std_devs, eigenvectors, eigenvalues, metadata,
          cat_feature_keys);
    }
#ifdef HAVE_ONEDAL
    case MLModelType::DECISION_TREE_REG: {
      const auto arch_len = static_cast<size_t>(r.get_u64());
      auto model_ptr =
          daal_model_from_bytes<decision_tree::regression::interface1::Model>(
              r.get_bytes(arch_len), arch_len);
      return std::make_shared<DecisionTreeRegressionModel>(
          model_ptr, metadata, cat_feature_keys);
    }
    case MLModelType::GBT_REG: {
      const auto arch_len = static_cast<size_t>(r.get_u64());
      auto model_ptr =
          daal_model_from_bytes<gbt::regression::interface1::Model>(
              r.get_bytes(arch_len), arch_len);
      return std::make_shared<GbtRegressionModel>(
          model_ptr, metadata, cat_feature_keys);
    }
    case MLModelType::RANDOM_FOREST_REG: {
      const auto backend_tag = r.get_u32();
      if (backend_tag == kRfBackendClassicDaal) {
        const auto arch_len = static_cast<size_t>(r.get_u64());
        auto model_ptr =
            daal_model_from_bytes<decision_forest::regression::interface1::Model>(
                r.get_bytes(arch_len), arch_len);
        const auto var_importance = r.get_dvec();
        const auto oob_error = r.get_f64();
        return std::make_shared<RandomForestRegressionModel>(
            model_ptr, metadata, cat_feature_keys, var_importance, oob_error);
      }
      if (backend_tag != kRfBackendOneApi) {
        throw std::runtime_error("Unknown random forest backend tag in model blob.");
      }
      const auto num_features = static_cast<int64_t>(r.get_u64());
      const auto arch_len = static_cast<size_t>(r.get_u64());
      const char* archive_bytes = r.get_bytes(arch_len);
      auto model = std::make_shared<df::model<df::task::regression>>();
      oneapi::dal::detail::binary_input_archive ar(
          reinterpret_cast<const oneapi::dal::byte_t*>(archive_bytes), arch_len);
      oneapi::dal::detail::deserialize(*model, ar);
      const auto var_importance = r.get_dvec();
      const auto oob_error = r.get_f64();
      return std::make_shared<OneAPIRandomForestRegressionModel>(
          std::move(model), metadata, cat_feature_keys, var_importance,
          oob_error, num_features);
    }
#endif  // HAVE_ONEDAL
    default:
      throw std::runtime_error(
          "Model deserialization is not supported for model type " +
          get_ml_model_type_str(model_type) + ".");
  }
}

}  // namespace

std::string serialize_model(const AbstractMLModel& model) {
  const auto payload = write_payload(model);
  const auto cat_keys_blob = cat_keys_to_blob(model.getCatFeatureKeys());
  BinWriter w;
  w.put_raw(kMagic, sizeof(kMagic));
  w.put_i32(static_cast<int32_t>(model.getModelType()));
  w.put_str(model.getModelMetadataStr());
  w.put_u64(cat_keys_blob.size());
  w.put_raw(cat_keys_blob.data(), cat_keys_blob.size());
  w.put_u64(payload.size());
  w.put_raw(payload.data(), payload.size());
  return w.buf();
}

std::shared_ptr<AbstractMLModel> deserialize_model(const std::string& blob) {
  BinReader r(blob.data(), blob.size());
  if (blob.size() < sizeof(kMagic) ||
      memcmp(r.get_bytes(sizeof(kMagic)), kMagic, sizeof(kMagic)) != 0) {
    throw std::runtime_error("Not a heavydb model blob (bad magic).");
  }
  const auto model_type = static_cast<MLModelType>(r.get_i32());
  const auto metadata_str = r.get_str();
  // AbstractMLModel's constructor base64-decodes its metadata argument, so
  // the decoded JSON stored in the blob must be re-encoded before
  // reconstruction.
  const auto metadata = metadata_str.empty()
                            ? std::string{}
                            : shared::encode_base64(metadata_str);
  const auto cat_keys_size = static_cast<size_t>(r.get_u64());
  const auto cat_keys =
      cat_keys_from_blob(r.get_bytes(cat_keys_size), cat_keys_size);
  const auto payload_size = static_cast<size_t>(r.get_u64());
  const char* payload = r.get_bytes(payload_size);
  return read_payload(model_type, metadata, cat_keys, payload, payload_size);
}

}  // namespace ml_model_serialization
