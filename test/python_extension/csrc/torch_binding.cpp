// A module with the name torch_extension gives it, and no more.
#include <Python.h>

#define INIT_OF(name) PyInit_##name
#define INIT(name) INIT_OF(name)

static PyModuleDef module = {PyModuleDef_HEAD_INIT, "_torch", nullptr, -1, nullptr};

PyMODINIT_FUNC INIT(TORCH_EXTENSION_NAME)() { return PyModule_Create(&module); }
