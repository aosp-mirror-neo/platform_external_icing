// Copyright (C) 2026 Google LLC
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <random>
#include <string>
#include <string_view>
#include <thread>  // NOLINT
#include <unordered_map>
#include <vector>

#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "icing/proto/schema.pb.h"
#include "icing/schema-builder.h"
#include "icing/schema/schema-util.h"
#include "icing/schema/scorable_property_manager.h"
#include "icing/store/document-filter-data.h"
#include "icing/testing/common-matchers.h"

namespace icing {
namespace lib {
namespace {

using ::testing::ElementsAre;
using ::testing::Pointee;

constexpr int kNumTypeConfigs = 1000;

SchemaTypeConfigProto CreateTypeConfig(std::string_view type_name) {
  return SchemaTypeConfigBuilder()
      .SetType(type_name)
      .AddProperty(PropertyConfigBuilder()
                       .SetName("subject")
                       .SetDataTypeString(TERM_MATCH_EXACT, TOKENIZER_PLAIN)
                       .SetCardinality(CARDINALITY_OPTIONAL))
      .AddProperty(PropertyConfigBuilder()
                       .SetName("scorableInt64")
                       .SetDataType(TYPE_INT64)
                       .SetScorableType(SCORABLE_TYPE_ENABLED)
                       .SetCardinality(CARDINALITY_REPEATED))
      .AddProperty(PropertyConfigBuilder()
                       .SetName("scorableDouble")
                       .SetDataType(TYPE_DOUBLE)
                       .SetScorableType(SCORABLE_TYPE_ENABLED)
                       .SetCardinality(CARDINALITY_REPEATED))
      .Build();
}

class ScorablePropertyManagerThreadSafetyTest : public ::testing::Test {
 protected:
  ScorablePropertyManagerThreadSafetyTest()
      : type_config_info_cache_(/*enable_schema_definition_deduping=*/true) {}

  void SetUp() override {
    for (int i = 0; i < kNumTypeConfigs; ++i) {
      std::string type_name = "Type" + std::to_string(i);
      ICING_ASSERT_OK(
          type_config_info_cache_.AddTypeConfig(CreateTypeConfig(type_name)));
      schema_id_to_type_map_.emplace(i, type_name);
    }
  }

  SchemaUtil::TypeConfigInfoCache type_config_info_cache_;
  std::unordered_map<SchemaTypeId, std::string> schema_id_to_type_map_;
};

TEST_F(ScorablePropertyManagerThreadSafetyTest, Test) {
  ScorablePropertyManager scorable_property_manager;

  constexpr int kNumCallsPerThread = 100;
  constexpr int kNumThreadsPerApi = 20;

  auto callable_get_scorable_property_index = [&](int thread_id, int seed) {
    std::default_random_engine random(seed);
    std::uniform_int_distribution<> type_id_dist(0, kNumTypeConfigs - 1);
    for (int i = 0; i < kNumCallsPerThread; ++i) {
      int type_id = type_id_dist(random);
      EXPECT_THAT(scorable_property_manager.GetScorablePropertyIndex(
                      type_id, "scorableDouble", type_config_info_cache_,
                      schema_id_to_type_map_),
                  IsOkAndHolds(0));
      EXPECT_THAT(scorable_property_manager.GetScorablePropertyIndex(
                      type_id, "scorableInt64", type_config_info_cache_,
                      schema_id_to_type_map_),
                  IsOkAndHolds(1));
    }
  };
  auto callable_get_ordered_scorable_property_info = [&](int thread_id,
                                                         int seed) {
    std::default_random_engine random(seed);
    std::uniform_int_distribution<> type_id_dist(0, kNumTypeConfigs - 1);
    for (int i = 0; i < kNumCallsPerThread; ++i) {
      int type_id = type_id_dist(random);
      EXPECT_THAT(
          scorable_property_manager.GetOrderedScorablePropertyInfo(
              type_id, type_config_info_cache_, schema_id_to_type_map_),
          IsOkAndHolds(Pointee(ElementsAre(
              EqualsScorablePropertyInfo("scorableDouble", TYPE_DOUBLE),
              EqualsScorablePropertyInfo("scorableInt64", TYPE_INT64)))));
    }
  };

  std::random_device rd;  // NOLINT
  int thread_count = 0;
  std::vector<std::thread> thread_objs;
  // Spawn threads for GetScorablePropertyIndex.
  for (int i = 0; i < kNumThreadsPerApi; ++i) {
    thread_objs.emplace_back(callable_get_scorable_property_index,
                             /*thread_id=*/thread_count++, /*seed=*/rd());
  }
  // Spawn threads for GetOrderedScorablePropertyInfo.
  for (int i = 0; i < kNumThreadsPerApi; ++i) {
    thread_objs.emplace_back(callable_get_ordered_scorable_property_info,
                             /*thread_id=*/thread_count++, /*seed=*/rd());
  }

  // Join threads.
  for (int i = 0; i < thread_count; ++i) {
    thread_objs[i].join();
  }
}

}  // namespace
}  // namespace lib
}  // namespace icing
