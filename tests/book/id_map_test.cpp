#include "bistlab/book/id_map.hpp"

#include <gtest/gtest.h>

#include <unordered_map>
#include <vector>

#include "bistlab/testing/rng.hpp"

namespace bistlab::book {
namespace {

TEST(IdMap, InsertFindErase) {
    IdMap m(8);
    EXPECT_EQ(m.find(5), kNil);
    m.insert(5, 50);
    m.insert(6, 60);
    EXPECT_EQ(m.find(5), 50U);
    EXPECT_EQ(m.find(6), 60U);
    EXPECT_EQ(m.find(7), kNil);
    m.erase(5);
    EXPECT_EQ(m.find(5), kNil);
    EXPECT_EQ(m.find(6), 60U);
}

// Id 0 is the empty-slot marker and never a valid order id; looking it up must miss even after
// entries have been erased (regression: a stale value in an emptied slot was returned).
TEST(IdMap, FindZeroAlwaysMisses) {
    IdMap m(8);
    EXPECT_EQ(m.find(0), kNil);
    m.insert(5, 50);
    m.erase(5);
    EXPECT_EQ(m.find(0), kNil);
}

TEST(IdMap, ClearForgetsEverything) {
    IdMap m(8);
    for (matching::OrderId id = 1; id <= 8; ++id)
        m.insert(id, static_cast<std::uint32_t>(id));
    m.clear();
    for (matching::OrderId id = 1; id <= 8; ++id) {
        EXPECT_EQ(m.find(id), kNil);
    }
}

// Ids that share low bits / are multiples of large powers of two stress collision chains.
TEST(IdMap, RandomChurnWithCollidingIdsMatchesUnorderedMap) {
    constexpr std::uint32_t kCap = 512;
    for (const std::uint64_t stride : {1ULL, 2ULL, 1024ULL, 1ULL << 32, 0x9E3779B97F4A7C15ULL}) {
        bistlab::testing::Rng rng(stride);
        IdMap m(kCap);
        std::unordered_map<matching::OrderId, std::uint32_t> model;
        std::vector<matching::OrderId> keys;
        for (int step = 0; step < 100'000; ++step) {
            const bool insert = model.size() < kCap && (model.empty() || rng.below(100) < 55);
            if (insert) {
                const matching::OrderId id = (1 + rng.below(2000)) * stride;
                if (id == 0 || model.count(id) != 0)
                    continue;
                const auto value = static_cast<std::uint32_t>(rng.below(1'000'000));
                m.insert(id, value);
                model[id] = value;
                keys.push_back(id);
            } else if (!keys.empty()) {
                const std::size_t k = rng.below(keys.size());
                const matching::OrderId id = keys[k];
                keys[k] = keys.back();
                keys.pop_back();
                ASSERT_EQ(m.find(id), model.at(id));
                m.erase(id);
                model.erase(id);
                ASSERT_EQ(m.find(id), kNil);
            }
            // Spot-check a random live key and a random probably-absent key.
            if (!keys.empty()) {
                const matching::OrderId id = keys[rng.below(keys.size())];
                ASSERT_EQ(m.find(id), model.at(id)) << "stride=" << stride;
            }
            const matching::OrderId absent = (2001 + rng.below(50)) * stride;
            if (absent != 0) {
                ASSERT_EQ(m.find(absent), kNil);
            }
        }
        for (const auto& [id, value] : model) {
            ASSERT_EQ(m.find(id), value);
        }
    }
}

}  // namespace
}  // namespace bistlab::book
