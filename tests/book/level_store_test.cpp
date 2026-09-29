// Both level stores must behave identically; a randomized model check compares each against a
// std::map keyed by price.

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

#include "../matching/engine_test_util.hpp"
#include "bistlab/book/level_store_ladder.hpp"
#include "bistlab/book/level_store_vector.hpp"
#include "bistlab/testing/rng.hpp"

namespace bistlab::book {
namespace {

using matching::testing::P;
using matching::testing::test_config;

template <class S>
class LevelStoreTest : public ::testing::Test {};
using StoreTypes = ::testing::Types<SortedVectorLevels, LadderLevels>;
TYPED_TEST_SUITE(LevelStoreTest, StoreTypes);

// Dereferences a pointer the test expects to be non-null. The explicit abort on null both fails
// loudly and lets gcc (-Wnull-dereference at -O3) see that the null path never continues.
template <class T>
T& must(T* p) {
    if (p == nullptr) {
        static_cast<void>(std::fputs("level_store_test: unexpected nullptr\n", stderr));
        std::abort();
    }
    return *p;
}

// Marks a freshly created level as occupied (the engine does this by queueing an order).
Level& create(auto& store, Price p) {
    Level& l = must(store.find_or_create(p));
    l.count = 1;
    l.total = Quantity::from_raw(static_cast<std::uint64_t>(p.raw()));  // any recognisable payload
    return l;
}

TYPED_TEST(LevelStoreTest, EmptyStoreHasNoBest) {
    TypeParam bids(test_config(), true);
    EXPECT_EQ(bids.best(), nullptr);
    EXPECT_EQ(bids.find(P("10.00")), nullptr);
}

TYPED_TEST(LevelStoreTest, BidBestIsHighestAskBestIsLowest) {
    TypeParam bids(test_config(), true);
    TypeParam asks(test_config(), false);
    for (const char* px : {"10.00", "9.99", "10.05", "50.00"}) {
        create(bids, P(px));
        create(asks, P(px));
    }
    EXPECT_EQ(must(bids.best()).price, P("50.00"));
    EXPECT_EQ(must(asks.best()).price, P("9.99"));
    bids.erase_best();
    asks.erase_best();
    EXPECT_EQ(must(bids.best()).price, P("10.05"));
    EXPECT_EQ(must(asks.best()).price, P("10.00"));
}

TYPED_TEST(LevelStoreTest, FindReturnsExistingAndErasedLevelsVanish) {
    TypeParam store(test_config(), true);
    create(store, P("10.00"));
    const Level& again = must(store.find_or_create(P("10.00")));
    EXPECT_EQ(again.total.raw(), static_cast<std::uint64_t>(P("10.00").raw()))
        << "find_or_create must not reset an existing level";
    ASSERT_NE(store.find(P("10.00")), nullptr);
    store.erase(P("10.00"));
    EXPECT_EQ(store.find(P("10.00")), nullptr);
    EXPECT_EQ(store.best(), nullptr);
}

TYPED_TEST(LevelStoreTest, AtReturnsTheExistingLevelWithoutCreating) {
    TypeParam store(test_config(), false);
    create(store, P("10.00"));
    create(store, P("10.05"));
    EXPECT_EQ(store.at(P("10.05")).price, P("10.05"));
    store.at(P("10.00")).total = Quantity::from_raw(7);
    EXPECT_EQ(must(store.find(P("10.00"))).total.raw(), 7U);
    EXPECT_EQ(must(store.best()).price, P("10.00"));
}

TYPED_TEST(LevelStoreTest, ForEachVisitsBestToWorstAndStopsEarly) {
    TypeParam asks(test_config(), false);
    for (const char* px : {"10.05", "9.99", "50.00", "10.00"})
        create(asks, P(px));
    std::vector<Price> seen;
    asks.for_each_level([&](const Level& l) {
        seen.push_back(l.price);
        return true;
    });
    EXPECT_EQ(seen, (std::vector<Price>{P("9.99"), P("10.00"), P("10.05"), P("50.00")}));

    seen.clear();
    asks.for_each_level([&](const Level& l) {
        seen.push_back(l.price);
        return seen.size() < 2;
    });
    EXPECT_EQ(seen.size(), 2U);
}

TYPED_TEST(LevelStoreTest, ExtremePricesOfTheConfiguredRange) {
    TypeParam bids(test_config(), true);
    create(bids, P("1.00"));
    create(bids, P("100.00"));
    EXPECT_EQ(must(bids.best()).price, P("100.00"));
    bids.erase_best();
    EXPECT_EQ(must(bids.best()).price, P("1.00"));
    bids.erase_best();
    EXPECT_EQ(bids.best(), nullptr);
}

TYPED_TEST(LevelStoreTest, ClearEmptiesTheStore) {
    TypeParam asks(test_config(), false);
    for (const char* px : {"10.05", "9.99", "50.00"})
        create(asks, P(px));
    asks.clear();
    EXPECT_EQ(asks.best(), nullptr);
    EXPECT_EQ(asks.find(P("9.99")), nullptr);
    create(asks, P("10.00"));  // usable again
    EXPECT_EQ(must(asks.best()).price, P("10.00"));
}

TYPED_TEST(LevelStoreTest, RandomOperationsMatchStdMap) {
    const auto config = test_config(2000);
    for (const bool is_bid : {true, false}) {
        bistlab::testing::Rng rng(is_bid ? 1 : 2);
        TypeParam store(config, is_bid);
        std::map<Price, std::uint64_t> model;  // price -> payload
        const std::int64_t lo = config.ticks.index_of(config.min_price);
        const auto span = static_cast<std::uint64_t>(config.tick_count());
        for (int step = 0; step < 30'000; ++step) {
            const Price p = config.ticks.price_at(lo + static_cast<std::int64_t>(rng.below(span)));
            if (rng.below(100) < 55) {
                if (model.count(p) == 0) {
                    const Level& l = create(store, p);
                    ASSERT_EQ(l.price, p);
                    model[p] = static_cast<std::uint64_t>(p.raw());
                }
            } else if (model.count(p) != 0) {
                store.erase(p);
                model.erase(p);
            }
            // best
            Level* best = store.best();
            if (model.empty()) {
                ASSERT_EQ(best, nullptr);
            } else {
                ASSERT_EQ(must(best).price, is_bid ? model.rbegin()->first : model.begin()->first);
            }
            ASSERT_EQ(store.find(p) != nullptr, model.count(p) != 0);
        }
        // Full ordered traversal.
        std::vector<Price> seen;
        store.for_each_level([&](const Level& l) {
            seen.push_back(l.price);
            return true;
        });
        std::vector<Price> want;
        want.reserve(model.size());
        for (const auto& kv : model)
            want.push_back(kv.first);
        if (is_bid)
            std::reverse(want.begin(), want.end());
        ASSERT_EQ(seen, want);
    }
}

}  // namespace
}  // namespace bistlab::book
