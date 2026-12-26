"""Adds two tensors on the GPU."""

import torch  # noqa: F401  (loads the libraries the extension is linked against)

from vector_add_ext import vector_add

__all__ = ["vector_add"]
