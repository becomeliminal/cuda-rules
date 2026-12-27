"""Imports the tally package, with no torch and no GPU."""

import importlib.util

import tally

assert importlib.util.find_spec("torch") is None
assert tally.total(21) == 42
print("ok")
