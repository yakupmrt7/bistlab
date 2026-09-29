// Phase 0 smoke test: proves the toolchain, GoogleTest wiring and sanitizer
// presets work. Contains no domain logic; replaced by real tests in Phase 1.
#include <gtest/gtest.h>

namespace {

TEST(Smoke, ToolchainIsCpp20) {
    EXPECT_GE(__cplusplus, 202002L);
}

TEST(Smoke, PointersAre64Bit) {
    EXPECT_EQ(sizeof(void*), 8U);
}

}  // namespace
