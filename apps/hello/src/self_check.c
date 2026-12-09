#include "self_check.h"
static volatile unsigned initialized = 0x12345678;
static volatile unsigned zeroed;
int self_check(void) {
 int ok = initialized == 0x12345678 && zeroed == 0;
 initialized = 0; zeroed = 1; return ok;
}
