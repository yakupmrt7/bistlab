#pragma once

// Counts global operator new / delete calls while an AllocationScope is alive. The replacement
// operators live in alloc_counter.cpp and are linked ONLY into the bistlab_alloc_tests executable,
// so the rest of the test suite is unaffected. Only C++ heap allocations are counted (operator
// new, all forms); direct malloc calls are not, which is fine because nothing in the engines
// calls malloc.

#include <cstdint>

namespace bistlab::testing {

class AllocationScope {
public:
    AllocationScope();
    ~AllocationScope();
    AllocationScope(const AllocationScope&) = delete;
    AllocationScope& operator=(const AllocationScope&) = delete;

    // operator new calls since construction.
    [[nodiscard]] std::uint64_t allocations() const;
    // operator delete calls since construction.
    [[nodiscard]] std::uint64_t deallocations() const;

private:
    std::uint64_t base_allocs_;
    std::uint64_t base_frees_;
};

}  // namespace bistlab::testing
