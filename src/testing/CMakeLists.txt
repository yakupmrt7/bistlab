add_library(bistlab_testing STATIC
  command_generator.cpp)
bistlab_configure_target(bistlab_testing)
target_link_libraries(bistlab_testing PUBLIC bistlab)
