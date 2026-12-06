#ifndef YAAI_USER_APPS_H
#define YAAI_USER_APPS_H
#include "boot_info.h"
#include "user_process.h"
void user_apps_initialize(const BootInfo *boot);
UserLoadResult user_app_launch(const char *name, unsigned *id);
const char *user_load_error(UserLoadResult result);
#endif
