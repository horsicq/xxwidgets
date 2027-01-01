/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_CODE_C_H
#define XXWIDGETS_CODE_C_H
#include "../xxwidgets_code_highlighter.h"
#ifdef __cplusplus
extern "C" {
#endif
/* The words and comment rules of one language for the C highlighter. Word
 * lists are separated by single spaces; NULL is an empty list. The struct and
 * its strings are borrowed for as long as a view uses them. */
typedef struct xxwidgets_code_c_rules {
    const char *keywords;
    const char *types;
    const char *constants;
    const char *line_comment; /* "//", "--", "#", "'", ";" or NULL. */
    const char *block_open;   /* Slash-star and its end in C, or NULL. */
    const char *block_close;
    int preprocessor;         /* A '#' that starts a line is a directive. */
    int ignore_case;          /* Words match in any case (ASCII). */
} xxwidgets_code_c_rules;

/* C, and languages with C-like tokens: KEYWORD, TYPE (also names ending in
 * "_t"), CONSTANT, FUNCTION (a name followed by "("), STRING, NUMBER, COMMENT
 * and PREPROCESSOR. The user argument of xxwidgets_codeview_set_highlighter is
 * an xxwidgets_code_c_rules; NULL is C. Block comments, and strings and
 * directives continued by a backslash, carry over lines. create is NULL. */
XXWIDGETS_API const xxwidgets_code_highlighter *xxwidgets_code_c_highlighter(void);
/* C++ and C# use the same lexer, each with its own keywords, types and constants. */
XXWIDGETS_API const xxwidgets_code_highlighter *xxwidgets_code_cpp_highlighter(void);
XXWIDGETS_API const xxwidgets_code_highlighter *xxwidgets_code_csharp_highlighter(void);
/* The default C rules. */
XXWIDGETS_API const xxwidgets_code_c_rules *xxwidgets_code_c_rules_c(void);
#ifdef __cplusplus
}
#endif
#endif
