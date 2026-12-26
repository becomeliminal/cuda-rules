#pragma once

__device__ inline float add_one(float a, float b) { return a + b; }

// Host code only: a change here leaves the PTX of every source as it is.
inline int add_header_version() { return 1; }
