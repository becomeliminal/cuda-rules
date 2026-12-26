// A dynamic initialiser and no external symbol: the host compiler names the
// function that runs the initialiser after the file nvcc compiles.
#include <cstdlib>

namespace {

// Kept though nothing launches it.
__attribute__((used)) __global__ void touch(int* x) { *x = 1; }

[[maybe_unused]] const bool verbose = std::getenv("VECTOR_ADD_VERBOSE") != nullptr;

}  // namespace
