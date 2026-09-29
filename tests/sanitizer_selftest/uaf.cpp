// Expected: AddressSanitizer: heap-use-after-free
#include <cstdio>

int main() {
    int* volatile p = new int(1);
    delete p;
    std::printf("%d\n", *p);  // BUG: read after free
    return 0;
}
