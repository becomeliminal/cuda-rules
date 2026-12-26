#include "base.h"

static int count = 0;

int announce() { return ++count; }

int announced() { return count; }
