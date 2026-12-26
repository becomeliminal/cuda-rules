// What kernel_a.cu shares with nothing else: the block size of its launch.
#ifndef VECTOR_ADD_COMMON_H_
#define VECTOR_ADD_COMMON_H_

constexpr int kThreadsPerBlock = 256;

#endif  // VECTOR_ADD_COMMON_H_
