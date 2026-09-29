include(GoogleTest)

add_executable(bistlab_tests
  smoke_test.cpp)
bistlab_configure_target(bistlab_tests)
target_link_libraries(bistlab_tests PRIVATE GTest::gtest_main)

gtest_discover_tests(bistlab_tests DISCOVERY_MODE PRE_TEST)
