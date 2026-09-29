add_library(bistlab STATIC
  price.cpp
  tick_table.cpp
  timestamp.cpp
  event_io.cpp)
bistlab_configure_target(bistlab)
target_include_directories(bistlab PUBLIC "${PROJECT_SOURCE_DIR}/include")

add_subdirectory(testing)
