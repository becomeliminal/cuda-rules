#include <pybind11/pybind11.h>

#include "total.h"

PYBIND11_MODULE(_total, m) {
    m.def("total", &total, "What count units are worth.");
}
