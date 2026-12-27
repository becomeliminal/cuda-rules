#include "standard.h"

template <Word T>
T twice(T x) {
    return x + x;
}

int twice_on_host(int x) { return twice(x); }
