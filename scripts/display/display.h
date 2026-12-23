#pragma once
#include <hardware/gralloc.h>
#include "fb_format.h"

extern gralloc_module_t HAL_MODULE_INFO_SYM;
int dand_target(buffer_handle_t buffer, int *stride, int *format);
int dand_open_fb(const hw_module_t *module, hw_device_t **device);
