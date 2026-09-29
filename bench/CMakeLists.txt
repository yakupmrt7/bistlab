add_executable(bistlab_bench
  smoke_bench.cpp)
bistlab_configure_target(bistlab_bench)
target_link_libraries(bistlab_bench PRIVATE benchmark::benchmark_main)
