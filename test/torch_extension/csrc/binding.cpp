#include "vector_add_kernel.h"

#include <torch/extension.h>

PYBIND11_MODULE(TORCH_EXTENSION_NAME, m) {
    m.def("vector_add", &vector_add, "a + b, elementwise, for two float32 tensors on one GPU.");
}
