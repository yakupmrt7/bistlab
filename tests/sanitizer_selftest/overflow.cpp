// Expected: UndefinedBehaviorSanitizer: runtime error: signed integer overflow
#include <climits>
#include <cstdio>

int main(int argc, char**) {
    volatile int big = INT_MAX;  // volatile: keep the compiler from folding the overflow away
    int r = big + argc;          // BUG: INT_MAX + 1
    std::printf("%d\n", r);
    return 0;
}
