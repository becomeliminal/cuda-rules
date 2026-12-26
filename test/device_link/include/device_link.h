// The function test/device_link compiles: a kernel in one file that calls a
// device function defined in another, and its host launcher.
#ifndef DEVICE_LINK_H_
#define DEVICE_LINK_H_

#ifdef __cplusplus
extern "C" {
#endif

// Doubles the n floats at in, in device memory, into out. Returns a
// cudaError_t as an int.
int device_link_apply(float* out, const float* in, int n);

#ifdef __cplusplus
}
#endif

#endif  // DEVICE_LINK_H_
