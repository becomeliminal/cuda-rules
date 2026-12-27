#include <Python.h>

#include "standard.h"

static PyModuleDef module = {PyModuleDef_HEAD_INIT, "standard", nullptr, -1, nullptr};

PyMODINIT_FUNC PyInit_standard() { return PyModule_Create(&module); }
