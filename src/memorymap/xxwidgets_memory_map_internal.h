/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_MEMORY_MAP_INTERNAL_H
#define XXWIDGETS_MEMORY_MAP_INTERNAL_H
#include "xxwidgets/xxwidgets_memory_map.h"

/* Only for an accepted Save As dialog, which confirms existing destinations. */
xxwidgets_status xxwidgets_memory_map_save_confirmed(xxwidgets_memory_map *view, xx_io_device *source, const char *path, const char **error);

/* Optional static message for the status line after a failed Dump all. */
xxwidgets_status xxwidgets_memory_map_dump_all_qt_status(xxwidgets_memory_map *view, xx_io_device *source, const char *directory, const char **error);
#endif
