/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_CODE_JAVASCRIPT_H
#define XXWIDGETS_CODE_JAVASCRIPT_H
#include "../xxwidgets_code_highlighter.h"
#ifdef __cplusplus
extern "C" {
#endif
/* JavaScript as DIE signature scripts use it: KEYWORD, BUILTIN (the DIE
 * script API names), FUNCTION (a name followed by "("), STRING ('', "" and
 * multi-line `` templates), COMMENT (// and multi-line block comments),
 * NUMBER and REGEX literals. It looks ahead past the line (for "(" after a
 * name and for a regex continued with a backslash). Stateless: create is NULL. */
XXWIDGETS_API const xxwidgets_code_highlighter *xxwidgets_code_javascript_highlighter(void);
#ifdef __cplusplus
}
#endif
#endif
