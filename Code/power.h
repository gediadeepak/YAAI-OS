#ifndef YAAI_POWER_H
#define YAAI_POWER_H
#include "boot_info.h"
// Runs the transition callback after a successful flush, before requesting firmware power control.
const char *power_finish(const BootInfo *boot, int restart, void (*transition)(int restart));
#endif
