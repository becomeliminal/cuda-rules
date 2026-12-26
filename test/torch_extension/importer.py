"""Imports the vector_add package beside torch, with no GPU."""

import torch
import vector_add

assert torch.__version__ == "2.13.0+cu130", torch.__version__
assert callable(vector_add.vector_add)
print("ok")
