#pragma once

// Host code of kernels.cu: value plus the offset the C++ libraries give.
int offset_on_host(int value);

// Adds offset(value) to each of data's elements, on the GPU.
void add_offset(int *data, int size, int value);
