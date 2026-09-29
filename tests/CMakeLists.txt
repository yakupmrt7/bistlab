include(GoogleTest)

add_executable(bistlab_tests
  smoke_test.cpp
  core/price_test.cpp
  core/quantity_test.cpp
  core/tick_table_test.cpp
  core/timestamp_test.cpp
  matching/engine_scenarios_test.cpp)
bistlab_configure_target(bistlab_tests)
target_link_libraries(bistlab_tests PRIVATE bistlab GTest::gtest_main)

gtest_discover_tests(bistlab_tests DISCOVERY_MODE PRE_TEST)
