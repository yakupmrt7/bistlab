#include "alloc_counter.hpp"

#include <atomic>
#include <cstdlib>
#include <new>

namespace {

std::atomic<bool> g_enabled{false};
std::atomic<std::uint64_t> g_allocs{0};
std::atomic<std::uint64_t> g_frees{0};

void note_alloc() noexcept {
    if (g_enabled.load(std::memory_order_relaxed))
        g_allocs.fetch_add(1, std::memory_order_relaxed);
}
void note_free() noexcept {
    if (g_enabled.load(std::memory_order_relaxed))
        g_frees.fetch_add(1, std::memory_order_relaxed);
}

void* checked_malloc(std::size_t n) {
    note_alloc();
    if (void* p = std::malloc(n != 0 ? n : 1))
        return p;
    throw std::bad_alloc();
}

void* checked_aligned(std::size_t n, std::size_t align) {
    note_alloc();
    void* p = nullptr;
    if (align < sizeof(void*))
        align = sizeof(void*);
    if (posix_memalign(&p, align, n != 0 ? n : 1) != 0)
        throw std::bad_alloc();
    return p;
}

}  // namespace

namespace bistlab::testing {

AllocationScope::AllocationScope()
    : base_allocs_(g_allocs.load(std::memory_order_relaxed)),
      base_frees_(g_frees.load(std::memory_order_relaxed)) {
    g_enabled.store(true, std::memory_order_relaxed);
}

AllocationScope::~AllocationScope() {
    g_enabled.store(false, std::memory_order_relaxed);
}

std::uint64_t AllocationScope::allocations() const {
    return g_allocs.load(std::memory_order_relaxed) - base_allocs_;
}
std::uint64_t AllocationScope::deallocations() const {
    return g_frees.load(std::memory_order_relaxed) - base_frees_;
}

}  // namespace bistlab::testing

// --- global replacement functions --------------------------------------------------------------
// EVERY replaceable form is defined. Sanitizer runtimes (e.g. TSan's) ship their own operator
// new/delete in one archive member; if any form is missing here the linker pulls that member in
// and reports multiple definitions for the rest.

void* operator new(std::size_t n) {
    return checked_malloc(n);
}
void* operator new[](std::size_t n) {
    return checked_malloc(n);
}
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
    note_alloc();
    return std::malloc(n != 0 ? n : 1);
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
    note_alloc();
    return std::malloc(n != 0 ? n : 1);
}
void* operator new(std::size_t n, std::align_val_t a) {
    return checked_aligned(n, static_cast<std::size_t>(a));
}
void* operator new[](std::size_t n, std::align_val_t a) {
    return checked_aligned(n, static_cast<std::size_t>(a));
}

void operator delete(void* p) noexcept {
    note_free();
    std::free(p);
}
void operator delete[](void* p) noexcept {
    note_free();
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    note_free();
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept {
    note_free();
    std::free(p);
}
void operator delete(void* p, const std::nothrow_t&) noexcept {
    note_free();
    std::free(p);
}
void operator delete[](void* p, const std::nothrow_t&) noexcept {
    note_free();
    std::free(p);
}
void operator delete(void* p, std::align_val_t) noexcept {
    note_free();
    std::free(p);
}
void operator delete[](void* p, std::align_val_t) noexcept {
    note_free();
    std::free(p);
}
void* operator new(std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept {
    try {
        return checked_aligned(n, static_cast<std::size_t>(a));
    } catch (...) {
        return nullptr;
    }
}
void* operator new[](std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept {
    try {
        return checked_aligned(n, static_cast<std::size_t>(a));
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept {
    note_free();
    std::free(p);
}
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept {
    note_free();
    std::free(p);
}

void operator delete(void* p, std::size_t, std::align_val_t) noexcept {
    note_free();
    std::free(p);
}
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept {
    note_free();
    std::free(p);
}
