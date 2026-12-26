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

/* File-menu entries without the Windows registry, always the current user's:
 *
 * macOS   ~/Library/Services/<id>.workflow, an Automator service: Finder shows
 *         it under Quick Actions, and in the Services menu.
 * KDE     <data>/kio/servicemenus/<id>.desktop, for Dolphin.
 * Nemo    <data>/nemo/actions/<id>.nemo_action.
 * GNOME   <data>/nautilus/scripts/<caption>, and
 * MATE    <config>/caja/scripts/<caption>: the menu shows the name of the file,
 *         so a comment line in the script says which program it belongs to.
 *
 * On Linux every installed file manager gets its entry; removing looks in all
 * of their folders. XXWIDGETS_CONTEXT_FREEDESKTOP builds the Linux part on
 * another POSIX system, for its test. */
#if !defined(_WIN32)
#if !defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif

#include "xxwidgets_context_posix.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#if defined(__APPLE__) && !defined(XXWIDGETS_CONTEXT_FREEDESKTOP)
#define CONTEXT_MACOS 1
#include <spawn.h>
extern char **environ;
#endif

#define CONTEXT_FILE_LIMIT (256 * 1024)

/* malloc'd; NULL when out of memory. */
static char *text_format(const char *format, ...)
{
    va_list arguments, copy;
    char *text = NULL;
    int length;
    va_start(arguments, format);
    va_copy(copy, arguments);
    length = vsnprintf(NULL, 0, format, copy);
    va_end(copy);
    if (length >= 0) text = (char *)malloc((size_t)length + 1);
    if (text) vsnprintf(text, (size_t)length + 1, format, arguments);
    va_end(arguments);
    return text;
}

/* Replaces each listed character by its text. malloc'd. */
static char *text_escape(const char *text, const char *characters, const char *const *replacements)
{
    size_t length = 0;
    const char *p, *found;
    char *escaped, *out;
    for (p = text; *p; ++p) length += (found = strchr(characters, *p)) ? strlen(replacements[found - characters]) : 1;
    escaped = out = (char *)malloc(length + 1);
    if (!escaped) return NULL;
    for (p = text; *p; ++p) {
        if ((found = strchr(characters, *p))) {
            size_t size = strlen(replacements[found - characters]);
            memcpy(out, replacements[found - characters], size);
            out += size;
        } else *out++ = *p;
    }
    *out = 0;
    return escaped;
}

static xxwidgets_status make_directories(const char *path)
{
    char *copy = text_format("%s", path), *p;
    xxwidgets_status status = XXWIDGETS_OK;
    struct stat info;
    if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
    for (p = copy + 1;; ++p) {
        char saved = *p;
        if (saved && saved != '/') continue;
        *p = 0;
        if (mkdir(copy, 0755) != 0 && (errno != EEXIST || stat(copy, &info) != 0 || !S_ISDIR(info.st_mode))) {
            status = XXWIDGETS_PLATFORM_ERROR;
            break;
        }
        if (!saved) break;
        *p = saved;
    }
    free(copy);
    return status;
}

/* Written beside the target and renamed over it, so that a file manager never
 * reads half of an entry. */
static xxwidgets_status write_file(const char *directory, const char *name, const char *text, mode_t mode)
{
    char *path = text_format("%s/%s", directory, name), *temporary = text_format("%s/.xxwidgets-XXXXXX", directory);
    size_t length = strlen(text), done = 0;
    xxwidgets_status status = path && temporary ? make_directories(directory) : XXWIDGETS_OUT_OF_MEMORY;
    if (status == XXWIDGETS_OK) {
        int file = mkstemp(temporary), okay = file >= 0;
        while (okay && done < length) {
            ssize_t count = write(file, text + done, length - done);
            if (count > 0) done += (size_t)count;
            else if (count == 0 || errno != EINTR) okay = 0;
        }
        if (okay && fchmod(file, mode) != 0) okay = 0;
        if (file >= 0 && close(file) != 0) okay = 0;
        if (okay && rename(temporary, path) != 0) okay = 0;
        if (!okay) {
            if (file >= 0) (void)unlink(temporary);
            status = XXWIDGETS_PLATFORM_ERROR;
        }
    }
    free(path);
    free(temporary);
    return status;
}

/* The text of a small regular file; NULL when there is none. */
static char *read_file(const char *path)
{
    struct stat info;
    char *text = NULL;
    size_t length = 0;
    int file = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (file < 0) return NULL;
    if (fstat(file, &info) == 0 && S_ISREG(info.st_mode) && info.st_size <= CONTEXT_FILE_LIMIT) text = (char *)malloc((size_t)info.st_size + 1);
    while (text && length < (size_t)info.st_size) {
        ssize_t count = read(file, text + length, (size_t)info.st_size - length);
        if (count > 0) length += (size_t)count;
        else if (count == 0 || errno != EINTR) break;
    }
    if (text) text[length] = 0;
    close(file);
    return text;
}

static xxwidgets_status remove_file(const char *path)
{
    return unlink(path) == 0 || errno == ENOENT || errno == ENOTDIR ? XXWIDGETS_OK : XXWIDGETS_PLATFORM_ERROR;
}

/* An absolute folder of the environment, or a folder of the home. */
static char *user_directory(const char *variable, const char *fallback)
{
    const char *value = variable ? getenv(variable) : NULL;
    if (value && value[0] == '/') return text_format("%s", value);
    value = getenv("HOME");
    return value && value[0] == '/' ? text_format("%s/%s", value, fallback) : NULL;
}

/* The path stands between double quotes in every format here; characters that
 * keep a meaning there are refused rather than escaped four different ways. */
static int quotable(const char *executable)
{
    return !strpbrk(executable, "\"\\`$%");
}

#ifdef CONTEXT_MACOS

static char *workflow_directory(const char *id)
{
    char *services = user_directory(NULL, "Library/Services"), *path = services ? text_format("%s/%s.workflow/Contents", services, id) : NULL;
    free(services);
    return path;
}

/* What the service runs. A program inside a bundle is opened as an
 * application: Launch Services hands the files to the running copy. */
static char *workflow_command(const char *executable)
{
    static const char *const entities[] = {"&amp;", "&lt;", "&gt;"};
    const char *contents = strstr(executable, ".app/Contents/MacOS/"), *next;
    char *command, *escaped;
    /* The innermost bundle. */
    while (contents && (next = strstr(contents + 1, ".app/Contents/MacOS/"))) contents = next;
    command = contents ? text_format("exec /usr/bin/open -a \"%.*s.app\" \"$@\"", (int)(contents - executable), executable)
                       : text_format("for file in \"$@\"; do \"%s\" \"$file\" >/dev/null 2>&1 & done", executable);
    escaped = command ? text_escape(command, "&<>", entities) : NULL;
    free(command);
    return escaped;
}

/* The system notices a new service by itself, but later. */
static void refresh_services(void)
{
    static char *const arguments[] = {(char *)"pbs", (char *)"-update", NULL};
    posix_spawn_file_actions_t actions;
    pid_t child;
    int state, error;
    if (posix_spawn_file_actions_init(&actions) != 0) return;
    (void)posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    (void)posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    error = posix_spawn(&child, "/System/Library/CoreServices/pbs", &actions, NULL, arguments, environ);
    (void)posix_spawn_file_actions_destroy(&actions);
    if (!error)
        while (waitpid(child, &state, 0) < 0 && errno == EINTR) {}
}

int xxw_context_posix_available(void)
{
    const char *home = getenv("HOME");
    return home && home[0] == '/';
}

xxwidgets_status xxw_context_posix_is_registered(const char *id, const char *executable, int *registered)
{
    char *directory = workflow_directory(id), *path = directory ? text_format("%s/document.wflow", directory) : NULL;
    char *command = workflow_command(executable), *text = path ? read_file(path) : NULL, *expected = command ? text_format("<string>%s</string>", command) : NULL;
    xxwidgets_status status = path && expected ? XXWIDGETS_OK : XXWIDGETS_OUT_OF_MEMORY;
    *registered = status == XXWIDGETS_OK && text && strstr(text, expected);
    free(directory);
    free(path);
    free(command);
    free(text);
    free(expected);
    return status;
}

#define PLIST_HEAD                                                                                             \
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"                                                             \
    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n" \
    "<plist version=\"1.0\">\n<dict>\n"

/* public.data: files, not folders. */
static const char workflow_info[] = PLIST_HEAD "<key>CFBundleIdentifier</key><string>xxwidgets.context.%s</string>\n"
                                               "<key>CFBundleName</key><string>%s</string>\n"
                                               "<key>NSServices</key>\n<array>\n<dict>\n"
                                               "<key>NSBackgroundColorName</key><string>background</string>\n"
                                               "<key>NSIconName</key><string>NSActionTemplate</string>\n"
                                               "<key>NSMenuItem</key><dict><key>default</key><string>%s</string></dict>\n"
                                               "<key>NSMessage</key><string>runWorkflowAsService</string>\n"
                                               "<key>NSRequiredContext</key><dict><key>NSApplicationIdentifier</key><string>com.apple.finder</string></dict>\n"
                                               "<key>NSSendFileTypes</key><array><string>public.data</string></array>\n"
                                               "</dict>\n</array>\n</dict>\n</plist>\n";

static const char workflow_document[] = PLIST_HEAD
    "<key>AMApplicationBuild</key><string>534</string>\n"
    "<key>AMApplicationVersion</key><string>2.10</string>\n"
    "<key>AMDocumentVersion</key><string>2</string>\n"
    "<key>actions</key>\n<array>\n<dict>\n<key>action</key>\n<dict>\n"
    "<key>AMAccepts</key><dict><key>Container</key><string>List</string><key>Optional</key><true/>"
    "<key>Types</key><array><string>com.apple.cocoa.string</string></array></dict>\n"
    "<key>AMActionVersion</key><string>2.0.3</string>\n"
    "<key>AMApplication</key><array><string>Automator</string></array>\n"
    "<key>AMParameterProperties</key><dict><key>COMMAND_STRING</key><dict/><key>CheckedForUserDefaultShell</key><dict/>"
    "<key>inputMethod</key><dict/><key>shell</key><dict/><key>source</key><dict/></dict>\n"
    "<key>AMProvides</key><dict><key>Container</key><string>List</string>"
    "<key>Types</key><array><string>com.apple.cocoa.string</string></array></dict>\n"
    "<key>ActionBundlePath</key><string>/System/Library/Automator/Run Shell Script.action</string>\n"
    "<key>ActionName</key><string>Run Shell Script</string>\n"
    "<key>ActionParameters</key>\n<dict>\n"
    "<key>COMMAND_STRING</key><string>%s</string>\n"
    "<key>CheckedForUserDefaultShell</key><true/>\n"
    "<key>inputMethod</key><integer>1</integer>\n"
    "<key>shell</key><string>/bin/sh</string>\n"
    "<key>source</key><string></string>\n</dict>\n"
    "<key>BundleIdentifier</key><string>com.apple.RunShellScript</string>\n"
    "<key>CFBundleVersion</key><string>2.0.3</string>\n"
    "<key>CanShowSelectedItemsWhenRun</key><false/>\n"
    "<key>CanShowWhenRun</key><true/>\n"
    "<key>Category</key><array><string>AMCategoryUtilities</string></array>\n"
    "<key>Class Name</key><string>RunShellScriptAction</string>\n"
    "<key>InputUUID</key><string>5B0E3C52-6D0B-4B0A-9C59-0C3E5D7A1F01</string>\n"
    "<key>OutputUUID</key><string>5B0E3C52-6D0B-4B0A-9C59-0C3E5D7A1F02</string>\n"
    "<key>UUID</key><string>5B0E3C52-6D0B-4B0A-9C59-0C3E5D7A1F03</string>\n"
    "<key>UnlocalizedApplications</key><array><string>Automator</string></array>\n"
    "<key>arguments</key><dict/>\n"
    "<key>isViewVisible</key><integer>1</integer>\n"
    "</dict>\n<key>isViewVisible</key><integer>1</integer>\n</dict>\n</array>\n"
    "<key>connectors</key><dict/>\n"
    "<key>workflowMetaData</key>\n<dict>\n"
    "<key>applicationBundleIDsByPath</key><dict/>\n<key>applicationPaths</key><array/>\n"
    "<key>inputTypeIdentifier</key><string>com.apple.Automator.fileSystemObject</string>\n"
    "<key>outputTypeIdentifier</key><string>com.apple.Automator.nothing</string>\n"
    "<key>presentationMode</key><integer>15</integer>\n"
    "<key>processesInput</key><false/>\n"
    "<key>serviceApplicationBundleID</key><string>com.apple.finder</string>\n"
    "<key>serviceApplicationPath</key><string>/System/Library/CoreServices/Finder.app</string>\n"
    "<key>serviceInputTypeIdentifier</key><string>com.apple.Automator.fileSystemObject</string>\n"
    "<key>serviceOutputTypeIdentifier</key><string>com.apple.Automator.nothing</string>\n"
    "<key>serviceProcessesInput</key><false/>\n"
    "<key>systemImageName</key><string>NSActionTemplate</string>\n"
    "<key>useAutomaticInputType</key><false/>\n"
    "<key>workflowTypeIdentifier</key><string>com.apple.Automator.servicesMenu</string>\n"
    "</dict>\n</dict>\n</plist>\n";

static xxwidgets_status remove_workflow(const char *id)
{
    static const char *const files[] = {"Info.plist", "document.wflow"};
    char *directory = workflow_directory(id), *path;
    xxwidgets_status status = directory ? XXWIDGETS_OK : XXWIDGETS_OUT_OF_MEMORY;
    size_t i;
    for (i = 0; status == XXWIDGETS_OK && i < 2; ++i) {
        path = text_format("%s/%s", directory, files[i]);
        status = path ? remove_file(path) : XXWIDGETS_OUT_OF_MEMORY;
        free(path);
    }
    /* Without its Info.plist the folder is no service; one that holds files
     * of somebody else stays. */
    if (status == XXWIDGETS_OK && rmdir(directory) == 0) {
        *strrchr(directory, '/') = 0;
        (void)rmdir(directory);
    }
    free(directory);
    return status;
}

xxwidgets_status xxw_context_posix_enable(const char *id, const char *caption, const char *executable)
{
    static const char *const entities[] = {"&amp;", "&lt;", "&gt;"};
    char *directory, *command, *title, *info, *document;
    xxwidgets_status status = XXWIDGETS_OUT_OF_MEMORY;
    if (!quotable(executable)) return XXWIDGETS_INVALID_ARGUMENT;
    directory = workflow_directory(id);
    command = workflow_command(executable);
    title = text_escape(caption, "&<>", entities);
    info = title ? text_format(workflow_info, id, title, title) : NULL;
    document = command ? text_format(workflow_document, command) : NULL;
    if (directory && info && document) {
        /* The document first: a service exists once Info.plist does. */
        status = write_file(directory, "document.wflow", document, 0644);
        if (status == XXWIDGETS_OK) status = write_file(directory, "Info.plist", info, 0644);
        if (status != XXWIDGETS_OK) (void)remove_workflow(id);
        refresh_services();
    }
    free(directory);
    free(command);
    free(title);
    free(info);
    free(document);
    return status;
}

xxwidgets_status xxw_context_posix_disable(const char *id)
{
    xxwidgets_status status = remove_workflow(id);
    refresh_services();
    return status;
}

#else

typedef enum manager_kind { MANAGER_KDE, MANAGER_NEMO, MANAGER_SCRIPTS } manager_kind;
static const struct context_manager {
    manager_kind kind;
    const char *program, *variable, *fallback, *folder, *selection;
} managers[] = {{MANAGER_KDE, "dolphin", "XDG_DATA_HOME", ".local/share", "kio/servicemenus", NULL},
                {MANAGER_NEMO, "nemo", "XDG_DATA_HOME", ".local/share", "nemo/actions", NULL},
                {MANAGER_SCRIPTS, "nautilus", "XDG_DATA_HOME", ".local/share", "nautilus/scripts", "NAUTILUS_SCRIPT_SELECTED_FILE_PATHS"},
                {MANAGER_SCRIPTS, "caja", "XDG_CONFIG_HOME", ".config", "caja/scripts", "CAJA_SCRIPT_SELECTED_FILE_PATHS"}};
#define MANAGER_COUNT (sizeof(managers) / sizeof(managers[0]))
#define SCRIPT_MARK "# xxwidgets-context: "

static int program_installed(const char *program)
{
    const char *path = getenv("PATH");
    while (path && *path) {
        size_t length = strcspn(path, ":");
        if (length && path[0] == '/') {
            char *file = text_format("%.*s/%s", (int)length, path, program);
            int found = file && access(file, X_OK) == 0;
            free(file);
            if (found) return 1;
        }
        path += length;
        if (*path) ++path;
    }
    return 0;
}

static char *manager_directory(const struct context_manager *manager)
{
    char *base = user_directory(manager->variable, manager->fallback), *path = base ? text_format("%s/%s", base, manager->folder) : NULL;
    free(base);
    return path;
}

static int script_belongs(const char *text, const char *id)
{
    const char *mark = strstr(text, "\n" SCRIPT_MARK);
    size_t length = strlen(id);
    if (!mark) return 0;
    mark += sizeof("\n" SCRIPT_MARK) - 1;
    return !strncmp(mark, id, length) && mark[length] == '\n';
}

/* Goes over this program's entries of a manager. With executable, *found says
 * whether one of them starts it; without, they are removed, except keep. */
static xxwidgets_status visit_entries(const struct context_manager *manager, const char *id, const char *executable, const char *keep, int *found)
{
    char *directory = manager_directory(manager), *path, *text, *quoted = executable ? text_format("\"%s\"", executable) : NULL;
    xxwidgets_status status = directory && (!executable || quoted) ? XXWIDGETS_OK : XXWIDGETS_OUT_OF_MEMORY;
    if (status == XXWIDGETS_OK && manager->kind != MANAGER_SCRIPTS) {
        path = text_format("%s/%s%s", directory, id, manager->kind == MANAGER_KDE ? ".desktop" : ".nemo_action");
        if (!path) status = XXWIDGETS_OUT_OF_MEMORY;
        else if (!executable) status = remove_file(path);
        else if ((text = read_file(path))) {
            if (strstr(text, quoted)) *found = 1;
            free(text);
        }
        free(path);
    } else if (status == XXWIDGETS_OK) {
        DIR *folder = opendir(directory);
        struct dirent *entry;
        while (folder && status == XXWIDGETS_OK && (entry = readdir(folder))) {
            if (entry->d_name[0] == '.') continue;
            path = text_format("%s/%s", directory, entry->d_name);
            text = path ? read_file(path) : NULL;
            if (!path) status = XXWIDGETS_OUT_OF_MEMORY;
            else if (text && script_belongs(text, id)) {
                if (executable) *found |= strstr(text, quoted) != NULL;
                else if (!keep || strcmp(keep, entry->d_name)) status = remove_file(path);
            }
            free(text);
            free(path);
        }
        if (folder) closedir(folder);
    }
    free(directory);
    free(quoted);
    return status;
}

static xxwidgets_status write_entry(const struct context_manager *manager, const char *id, const char *caption, const char *executable)
{
    static const char *const backslash[] = {"\\\\"}, *const slash[] = {"-"};
    char *directory = manager_directory(manager), *title = NULL, *name = NULL, *text = NULL, *path, *previous;
    xxwidgets_status status = XXWIDGETS_OUT_OF_MEMORY;
    if (manager->kind == MANAGER_SCRIPTS) {
        /* The first files only, as Explorer does: each opens a window. */
        name = text_escape(caption, "/", slash);
        if (name && name[0] == '.') name[0] = '-';
        text = text_format("#!/bin/sh\n" SCRIPT_MARK "%s\n"
                           "printf '%%s\\n' \"$%s\" | head -n 15 | while IFS= read -r file; do\n"
                           "    [ -f \"$file\" ] && \"%s\" \"$file\" </dev/null >/dev/null 2>&1 &\n"
                           "done\n",
                           id, manager->selection, executable);
    } else {
        title = text_escape(caption, "\\", backslash);
        name = text_format("%s%s", id, manager->kind == MANAGER_KDE ? ".desktop" : ".nemo_action");
        if (title && manager->kind == MANAGER_KDE)
            text = text_format("[Desktop Entry]\nType=Service\nMimeType=application/octet-stream;\nActions=open;\n\n"
                               "[Desktop Action open]\nName=%s\nExec=\"%s\" %%f\n",
                               title, executable);
        else if (title) text = text_format("[Nemo Action]\nName=%s\nExec=\"%s\" %%F\nSelection=s\nExtensions=nodirs;\n", title, executable);
    }
    if (directory && name && text) {
        status = XXWIDGETS_OK;
        path = text_format("%s/%s", directory, name);
        if (!path) status = XXWIDGETS_OUT_OF_MEMORY;
        else if (manager->kind == MANAGER_SCRIPTS && access(path, F_OK) == 0) {
            /* A script of the same name that is not ours stays. */
            previous = read_file(path);
            if (!previous || !script_belongs(previous, id)) status = XXWIDGETS_PLATFORM_ERROR;
            free(previous);
        }
        free(path);
        /* KDE runs only entries marked as executable. */
        if (status == XXWIDGETS_OK) status = write_file(directory, name, text, manager->kind == MANAGER_NEMO ? 0644 : 0755);
        /* The entry under an earlier caption. */
        if (status == XXWIDGETS_OK && manager->kind == MANAGER_SCRIPTS) status = visit_entries(manager, id, NULL, name, NULL);
    }
    free(directory);
    free(title);
    free(name);
    free(text);
    return status;
}

int xxw_context_posix_available(void)
{
    const char *home = getenv("HOME");
    size_t i;
    if (!home || home[0] != '/') return 0;
    for (i = 0; i < MANAGER_COUNT; ++i)
        if (program_installed(managers[i].program)) return 1;
    return 0;
}

xxwidgets_status xxw_context_posix_is_registered(const char *id, const char *executable, int *registered)
{
    xxwidgets_status status = XXWIDGETS_OK;
    size_t i;
    *registered = 0;
    for (i = 0; status == XXWIDGETS_OK && i < MANAGER_COUNT; ++i) status = visit_entries(&managers[i], id, executable, NULL, registered);
    return status;
}

xxwidgets_status xxw_context_posix_disable(const char *id)
{
    xxwidgets_status status = XXWIDGETS_OK, next;
    size_t i;
    for (i = 0; i < MANAGER_COUNT; ++i) {
        next = visit_entries(&managers[i], id, NULL, NULL, NULL);
        if (status == XXWIDGETS_OK) status = next;
    }
    return status;
}

xxwidgets_status xxw_context_posix_enable(const char *id, const char *caption, const char *executable)
{
    xxwidgets_status status = XXWIDGETS_UNAVAILABLE;
    size_t i;
    if (!quotable(executable)) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < MANAGER_COUNT; ++i) {
        if (!program_installed(managers[i].program)) continue;
        status = write_entry(&managers[i], id, caption, executable);
        if (status != XXWIDGETS_OK) {
            (void)xxw_context_posix_disable(id);
            break;
        }
    }
    return status;
}
#endif
#else
typedef int xxwidgets_context_posix_unused;
#endif
