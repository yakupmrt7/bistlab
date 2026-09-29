# Deliberately buggy programs used ONLY by scripts/sanitizer_selftest.sh.
# Reached only when -DBISTLAB_BUILD_SANITIZER_SELFTEST=ON (default OFF); never part of
# the default build, ctest or CI. Intentionally NOT linked to bistlab_options: no
# -Werror or clang-tidy, since these files are supposed to contain bugs.
set(_selftest_programs clean uaf overflow race)
foreach(_p IN LISTS _selftest_programs)
  add_executable(selftest_${_p} ${_p}.cpp)
  set_target_properties(selftest_${_p} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/sanitizer_selftest"
    CXX_CLANG_TIDY "")
endforeach()
target_link_libraries(selftest_race PRIVATE Threads::Threads)
target_link_libraries(selftest_clean PRIVATE Threads::Threads)
