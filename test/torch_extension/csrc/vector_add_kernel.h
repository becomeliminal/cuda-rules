#pragma once

#include <ATen/ATen.h>

// a + b, elementwise, computed on the GPU both tensors are on.
at::Tensor vector_add(const at::Tensor& a, const at::Tensor& b);
