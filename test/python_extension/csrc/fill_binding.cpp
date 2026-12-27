// A binding with CPython's own API, and no binding library.
#include <Python.h>

#include "fill.h"

static PyObject* filled(PyObject*, PyObject* args) {
    int size;
    float value;
    if (!PyArg_ParseTuple(args, "if", &size, &value)) {
        return nullptr;
    }
    float* data = nullptr;
    cudaError_t error = cudaMalloc(&data, size * sizeof(float));
    if (error == cudaSuccess) {
        error = fill(data, size, value);
        cudaFree(data);
    }
    return PyUnicode_FromString(cudaGetErrorName(error));
}

static PyMethodDef methods[] = {
    {"filled", filled, METH_VARARGS, "Fills an array on the GPU, and names the runtime's error."},
    {nullptr, nullptr, 0, nullptr},
};

static PyModuleDef module = {PyModuleDef_HEAD_INIT, "_fill", nullptr, -1, methods};

PyMODINIT_FUNC PyInit__fill() { return PyModule_Create(&module); }
