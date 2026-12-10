#ifndef PRISMOS_PLATFORM_FILESYSTEM_SERVICE_H
#define PRISMOS_PLATFORM_FILESYSTEM_SERVICE_H

#include <stdint.h>

int32_t filesystem_dispatch(uint32_t pid, uint32_t operation, uint32_t address);

#endif
