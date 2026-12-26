/* Copyright (c) 2026 hors<horsicq@gmail.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef XXWIDGETS_CONTEXT_POSIX_H
#define XXWIDGETS_CONTEXT_POSIX_H

#include "xxwidgets/xxwidgets_context_options.h"

/* File-menu entries of macOS and of the Linux file managers. The caller has
 * checked the texts: id is one ASCII component, caption is nonempty UTF-8
 * without controls, executable an existing absolute path. */
int xxw_context_posix_available(void);
xxwidgets_status xxw_context_posix_is_registered(const char *id, const char *executable, int *registered);
xxwidgets_status xxw_context_posix_enable(const char *id, const char *caption, const char *executable);
xxwidgets_status xxw_context_posix_disable(const char *id);

#endif
