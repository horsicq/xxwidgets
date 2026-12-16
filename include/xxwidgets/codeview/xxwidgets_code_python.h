/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_CODE_PYTHON_H
#define XXWIDGETS_CODE_PYTHON_H
#include "../xxwidgets_code_highlighter.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Python 3 (and Python 2: print/exec statements, `repr`, <>, 0777 and 10L)
 * for XXWIDGETS_CODEVIEW. Styles: KEYWORD (with the soft keywords match,
 * case and type at the start of their statements, and _ in a case pattern),
 * CONSTANT (True, False, None, ...), BUILTIN (builtin functions and
 * exceptions), TYPE (builtin types), FUNCTION/CLASS (the name after def and
 * class), DECORATOR, COMMENT, NUMBER, STRING and STRING_ESCAPE (all prefixes
 * r, u, b, f, t and their pairs in any case; f/t replacement fields are
 * highlighted as code), OPERATOR, PUNCTUATION and ERROR (invalid numbers,
 * stray characters). Triple-quoted strings, strings continued with a
 * backslash and replacement fields of triple-quoted f-strings go on over
 * lines. Plain names stay TEXT. Stateless (create is NULL); no allocation. */
XXWIDGETS_API const xxwidgets_code_highlighter *xxwidgets_code_python_highlighter(void);
#ifdef __cplusplus
}
#endif
#endif
