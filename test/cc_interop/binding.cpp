#include "kernels.h"

#include <pybind11/pybind11.h>

PYBIND11_MODULE(TORCH_EXTENSION_NAME, m) { m.def("offset_on_host", &offset_on_host); }
