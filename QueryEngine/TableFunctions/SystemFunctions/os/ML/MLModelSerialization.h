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

/**
 * @file MLModelSerialization.h
 * @brief Binary persistence for fitted ML models in g_ml_models.
 *
 * Models are serialized to a self-describing little-endian blob:
 *
 *   [8B  magic "HDBML001"]
 *   [4B  i32 MLModelType]
 *   [8B  u64 metadata_len][metadata bytes]         user metadata string
 *   [8B  u64 cat_keys_len][cat keys blob]          cat_feature_keys_
 *   [8B  u64 payload_len][payload bytes]           per-model-type payload
 *
 * The cat keys blob is [8B num_cols] then per column
 * [8B num_keys][per key: 8B len + bytes].
 *
 * Payload layouts:
 *   LINEAR_REG         : u64 n, n*f64 coefs
 *   PCA                : vec<f64> means, vec<f64> std_devs,
 *                        u64 n_components, n_components * vec<f64> eigenvector,
 *                        vec<f64> eigenvalues
 *   DECISION_TREE_REG  : DAAL InputDataArchive bytes
 *   GBT_REG            : u64 num_features, DAAL archive bytes
 *   RANDOM_FOREST_REG  : u32 backend_tag (1=classic DAAL, 2=oneAPI),
 *                        then per backend:
 *                          classic: u64 arch_len, DAAL archive bytes
 *                          oneapi : u64 num_features, u64 arch_len,
 *                                   oneAPI archive bytes
 *                        then common: vec<f64> var_importance, f64 oob_error
 *
 * Blobs are intended for same-build restore. DAAL and oneAPI archive
 * formats carry their own version headers but are not guaranteed stable
 * across oneDAL releases; cross-engine portability is a separate
 * conversion problem.
 */

#pragma once

#include <memory>
#include <string>

class AbstractMLModel;

namespace ml_model_serialization {

std::string serialize_model(const AbstractMLModel& model);

std::shared_ptr<AbstractMLModel> deserialize_model(const std::string& blob);

}  // namespace ml_model_serialization
