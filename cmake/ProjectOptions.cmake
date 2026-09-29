# bistlab_options: interface target carrying warnings and the include path.
# Link it (PRIVATE) from every bistlab target; it is NOT applied to dependencies.
add_library(bistlab_options INTERFACE)
target_include_directories(bistlab_options INTERFACE "${PROJECT_SOURCE_DIR}/include")

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(bistlab_options INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
    -Wold-style-cast -Wnon-virtual-dtor -Woverloaded-virtual
    -Wcast-align -Wnull-dereference -Wdouble-promotion -Wformat=2)
  if(BISTLAB_WERROR)
    target_compile_options(bistlab_options INTERFACE -Werror)
  endif()
elseif(MSVC)
  message(FATAL_ERROR "MSVC is not supported (Linux/macOS only)")
endif()

# Registers a bistlab target: options + optional clang-tidy.
function(bistlab_configure_target target)
  target_link_libraries(${target} PRIVATE bistlab_options)
  if(BISTLAB_CLANG_TIDY)
    find_program(BISTLAB_CLANG_TIDY_EXE NAMES clang-tidy REQUIRED)
    set_target_properties(${target} PROPERTIES
      CXX_CLANG_TIDY "${BISTLAB_CLANG_TIDY_EXE};--warnings-as-errors=*")
  endif()
endfunction()
