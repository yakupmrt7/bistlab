include(GoogleTest)

add_executable(bistlab_tests
  smoke_test.cpp
  core/price_test.cpp
  core/quantity_test.cpp
  core/tick_table_test.cpp
  core/latency_histogram_test.cpp
  core/timestamp_test.cpp
  matching/engine_scenarios_test.cpp
  book/hier_bitmap_test.cpp
  book/id_map_test.cpp
  book/order_pool_test.cpp
  book/level_store_test.cpp
  matching/determinism_test.cpp
  fuzz/fuzz_test.cpp
  fuzz/engine_fuzz_test.cpp)
bistlab_configure_target(bistlab_tests)
target_link_libraries(bistlab_tests PRIVATE bistlab_testing GTest::gtest_main Threads::Threads)

gtest_discover_tests(bistlab_tests DISCOVERY_MODE PRE_TEST)
