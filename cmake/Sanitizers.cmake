# Applies -fsanitize=... globally (compile + link) when BISTLAB_SANITIZE is set.
# ASan and TSan are mutually exclusive; UBSan combines with ASan.
if(NOT BISTLAB_SANITIZE)
  return()
endif()

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  message(FATAL_ERROR "Sanitizers require GCC or Clang (got ${CMAKE_CXX_COMPILER_ID})")
endif()

if("thread" IN_LIST BISTLAB_SANITIZE AND "address" IN_LIST BISTLAB_SANITIZE)
  message(FATAL_ERROR "ThreadSanitizer cannot be combined with AddressSanitizer")
endif()

list(JOIN BISTLAB_SANITIZE "," _bistlab_san)
message(STATUS "bistlab: sanitizers enabled: ${_bistlab_san}")

add_compile_options(-fsanitize=${_bistlab_san} -fno-omit-frame-pointer -fno-optimize-sibling-calls)
add_link_options(-fsanitize=${_bistlab_san})

if("undefined" IN_LIST BISTLAB_SANITIZE)
  # Make UB fatal so CI cannot pass with a printed-but-ignored report.
  add_compile_options(-fno-sanitize-recover=undefined)
endif()
