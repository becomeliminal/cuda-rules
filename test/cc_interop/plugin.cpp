#include "base.h"

// Nothing refers to this file, so only an alwayslink library brings it into a
// program.
int plugin_order = announce();
