// The host half nvcc compiles for a .cu file with a dynamic initialiser, under
// the name nvcc gives it. tmpxft.o is this file compiled by
//   g++ -O2 -fPIC -c tmpxft_0001091e_00000000-6_vector_add.cudafe1.cpp -o tmpxft.o
#include <cstdlib>

namespace {

const bool verbose = std::getenv("VECTOR_ADD_VERBOSE") != nullptr;

}  // namespace

bool vector_add_verbose() { return verbose; }
