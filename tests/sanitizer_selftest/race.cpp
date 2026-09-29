// Expected: ThreadSanitizer: data race
#include <cstdio>
#include <thread>

int main() {
    int counter = 0;  // BUG: unsynchronized write from two threads
    std::thread t([&] {
        for (int i = 0; i < 1000; ++i)
            ++counter;
    });
    for (int i = 0; i < 1000; ++i)
        ++counter;
    t.join();
    std::printf("%d\n", counter);
    return 0;
}
