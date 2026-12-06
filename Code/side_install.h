#ifndef YAAI_SIDE_INSTALL_H
#define YAAI_SIDE_INSTALL_H
#include "uefi.h"

enum { SIDE_NONE, SIDE_READY, SIDE_FAILED, SIDE_BOOT_FAILED };
int side_installed(File *root);
int side_install(SystemTable *system, void *image_handle, void *source, const void *image, uint64_t size);

#endif
