// Control: correct heap use, defined arithmetic, a properly synchronized counter.
// Must exit 0 with no sanitizer output under every preset.
#include <atomic>
#include <climits>
#include <cstdio>
#include <thread>

int main(int argc, char**) {
    int* p = new int(42);
    int v = *p;
    delete p;

    volatile int big = INT_MAX;
    int safe = big - argc;  // defined: stays in range

    std::atomic<int> counter{0};
    std::thread t([&] { counter.fetch_add(1); });
    counter.fetch_add(1);
    t.join();

    std::printf("clean: %d %d %d\n", v, safe, counter.load());
    return 0;
}
