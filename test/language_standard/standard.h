#pragma once

// Every pass of a compile, a GPU's and the host's, has the standard WANT.
static_assert(__cplusplus == WANT, "another C++ standard");

#if WANT >= 202002L
template <typename T>
concept Word = sizeof(T) == 4;
#else
#define Word typename
#endif
