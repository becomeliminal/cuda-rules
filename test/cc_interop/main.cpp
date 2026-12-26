#include "base.h"
#include "kernels.h"

#include <cstdio>

// Runs host code alone, so it needs no GPU: a function of the .cu file that
// calls into the C++ libraries, and the library that announces itself.
int main() {
    int offset = offset_on_host(2);
    int libraries = announced();
    std::printf("offset %d, libraries %d\n", offset, libraries);
    return offset == 42 && libraries == 1 ? 0 : 1;
}
