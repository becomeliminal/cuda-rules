// dlopen_check loads the shared object named by its argument with every
// symbol resolved now, and exits 1 with the loader's message when it cannot.
#include <dlfcn.h>
#include <stdio.h>

int main(int argc, char** argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: dlopen_check <shared object>\n");
    return 2;
  }
  if (!dlopen(argv[1], RTLD_NOW)) {
    fprintf(stderr, "dlopen_check: %s\n", dlerror());
    return 1;
  }
  return 0;
}
