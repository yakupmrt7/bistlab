add_executable(fuzz_engine fuzz_engine.cpp)
bistlab_configure_target(fuzz_engine)
target_link_libraries(fuzz_engine PRIVATE bistlab_testing Threads::Threads)
