/* Copyright (c) 2026 hors<horsicq@gmail.com>
 * SPDX-License-Identifier: MIT
 */
#include "xxwidgets_internal.h"
#include "xxwidgets/xxwidgets_tr.h"
#include "xxfclib/io/xx_io.h"
#include "xxfclib/strings/xx_string.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <strsafe.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <mach-o/dyld.h>
#endif
#endif

static xxwidgets_app *bound_app;

void xxwidgets_tr_bind(xxwidgets_app *app)
{
    bound_app = app;
}

xxwidgets_status xxwidgets_tr_open(xxwidgets_app *app, const char *path, const char *environment, size_t *error_line)
{
    const char *selected = path;
    char *owned = NULL;
    xxwidgets_status status;
    if (error_line) *error_line = 0;
    if (!app || (path && !path[0])) return XXWIDGETS_INVALID_ARGUMENT;
    if (!path && environment) {
#ifdef _WIN32
        wchar_t *name = xx_str_utf8_to_unicode(environment);
        const wchar_t *value = name ? _wgetenv(name) : NULL;
        if (value) owned = xx_str_unicode_to_utf8(value);
        if (!name || (value && !owned)) {
            xx_str_wfree(name);
            return XXWIDGETS_OUT_OF_MEMORY;
        }
        xx_str_wfree(name);
        selected = owned;
#else
        selected = getenv(environment);
#endif
    }
    if (selected && selected[0]) status = xxwidgets_app_load_po_file(app, selected, error_line);
    else status = xxwidgets_app_clear_translation(app);
#ifdef _WIN32
    xx_str_free(owned);
#else
    (void)owned;
#endif
    if (status == XXWIDGETS_OK) bound_app = app;
    return status;
}

const char *xxwidgets_tr(const char *text)
{
    return xxwidgets_app_gettext(bound_app, text);
}

/* Tokens must match byte for byte. Escaped %% does not consume an argument. */
static int next_conversion(const char **cursor, const char **start, size_t *length)
{
    const char *p = *cursor;
    while (*p) {
        if (*p++ != '%') continue;
        if (*p == '%') {
            ++p;
            continue;
        }
        *start = p - 1;
        while (*p && strchr("-+ #0'", *p)) ++p;
        if (*p == '*') ++p;
        else
            while (*p >= '0' && *p <= '9') ++p;
        if (*p == '.') {
            ++p;
            if (*p == '*') ++p;
            else
                while (*p >= '0' && *p <= '9') ++p;
        }
        if (*p == 'h' || *p == 'l') {
            char c = *p++;
            if (*p == c) ++p;
        } else if (*p && strchr("jztLw", *p)) ++p;
        else if (*p == 'I') {
            ++p;
            if ((p[0] == '3' && p[1] == '2') || (p[0] == '6' && p[1] == '4')) p += 2;
        }
        if (!*p || !strchr("diouxXfFeEgGaAcCsSp@", *p)) return -1;
        *length = (size_t)(++p - *start);
        *cursor = p;
        return 1;
    }
    *cursor = p;
    return 0;
}

const char *xxwidgets_tr_check_format(const char *format, const char *translated)
{
    const char *a = format, *b = translated, *sa = NULL, *sb = NULL;
    if (!format) return "";
    if (!translated) return format;
    for (;;) {
        size_t na = 0, nb = 0;
        int ra = next_conversion(&a, &sa, &na), rb = next_conversion(&b, &sb, &nb);
        if (ra < 0 || rb < 0 || ra != rb) return format;
        if (!ra) return translated;
        if (na != nb || memcmp(sa, sb, na)) return format;
    }
}

const char *xxwidgets_tr_format(const char *format)
{
    return format ? xxwidgets_tr_check_format(format, xxwidgets_tr(format)) : "";
}

const char *xxwidgets_tr_plural(const char *singular, const char *plural, unsigned long long n)
{
    if (!singular || !plural) return singular ? singular : plural ? plural : "";
    return xxwidgets_tr_check_format(n == 1 ? singular : plural, xxwidgets_app_ngettext(bound_app, singular, plural, n));
}

int xxwidgets_tr_snprintf(char *buffer, size_t capacity, const char *format, ...)
{
    va_list args;
    int length;
    if ((!buffer && capacity) || !format) return -1;
    va_start(args, format);
    length = vsnprintf(buffer, capacity, xxwidgets_tr_format(format), args);
    va_end(args);
    if (capacity) {
        size_t end, start, lead;
        unsigned int byte, needed;
        buffer[capacity - 1] = 0;
        end = strlen(buffer);
        start = end;
        while (start && ((unsigned char)buffer[start - 1] & 0xc0) == 0x80) --start;
        if (end && start) {
            lead = start - 1;
            byte = (unsigned char)buffer[lead];
            needed = byte < 0x80 ? 1u : byte < 0xe0 ? 2u : byte < 0xf0 ? 3u : 4u;
            if (end - lead < needed) buffer[lead] = 0;
        }
    }
    return length;
}

#ifdef _WIN32
/* Bounded wide formatting; a truncated final surrogate pair is removed. */
static int format_wide(wchar_t *buffer, size_t capacity, const wchar_t *format, va_list args)
{
    HRESULT result = StringCchVPrintfW(buffer, capacity, format, args);
    size_t end = wcslen(buffer);
    if (end && buffer[end - 1] >= 0xd800 && buffer[end - 1] <= 0xdbff) buffer[end - 1] = 0;
    return SUCCEEDED(result) ? (int)wcslen(buffer) : -1;
}
int xxwidgets_tr_swprintf(wchar_t *buffer, size_t capacity, const wchar_t *format, ...)
{
    char *source;
    wchar_t *wide;
    va_list args;
    int length;
    if (!buffer || !capacity || !format) return -1;
    source = xx_str_unicode_to_utf8(format);
    wide = source ? xx_str_utf8_to_unicode(xxwidgets_tr_format(source)) : NULL;
    va_start(args, format);
    length = format_wide(buffer, capacity, wide ? wide : format, args);
    va_end(args);
    xx_str_free(source);
    xx_str_wfree(wide);
    return length;
}
int xxwidgets_tr_swprintf_utf8(wchar_t *buffer, size_t capacity, const char *format, ...)
{
    wchar_t *wide;
    va_list args;
    int length;
    if (!buffer || !capacity || !format) return -1;
    wide = xx_str_utf8_to_unicode(format);
    if (!wide) {
        buffer[0] = 0;
        return -1;
    }
    va_start(args, format);
    length = format_wide(buffer, capacity, wide, args);
    va_end(args);
    xx_str_wfree(wide);
    return length;
}
#endif

/* The path of a --translation argument at argv[i]: 0 for another argument,
 * else how many arguments it takes; *path is NULL when it is missing. */
static int translation_argument(int argc, char **argv, int i, const char **path)
{
    static const char option[] = "--translation";
    const size_t length = sizeof(option) - 1;
    if (strncmp(argv[i], option, length)) return 0;
    if (argv[i][length] == '=') {
        *path = argv[i][length + 1] ? argv[i] + length + 1 : NULL;
        return 1;
    }
    if (argv[i][length]) return 0;
    *path = i + 1 < argc && argv[i + 1][0] ? argv[i + 1] : NULL;
    return 2;
}

int xxwidgets_tr_arguments(int *argc, char **argv, const char **path)
{
    const char *selected = NULL, *found;
    int i, used, count = 1;
    if (!argc || !argv || !path || *argc < 1) return 0;
    for (i = 1; i < *argc && strcmp(argv[i], "--"); i += used ? used : 1) {
        used = translation_argument(*argc, argv, i, &found);
        if (used && !found) return 0;
        if (used) selected = found;
    }
    for (i = 1; i < *argc && strcmp(argv[i], "--");) {
        used = translation_argument(*argc, argv, i, &found);
        if (used) i += used;
        else argv[count++] = argv[i++];
    }
    while (i < *argc) argv[count++] = argv[i++];
    argv[count] = NULL;
    *argc = count;
    *path = selected;
    return 1;
}

static const xxwidgets_tr_language languages[] = {
    {"ar", "\xd8\xa7\xd9\x84\xd8\xb9\xd8\xb1\xd8\xa8\xd9\x8a\xd8\xa9 (Arabic)", 1},
    {"bn", "\xe0\xa6\xac\xe0\xa6\xbe\xe0\xa6\x82\xe0\xa6\xb2\xe0\xa6\xbe (Bangla)", 0},
    {"de", "Deutsch (German)", 0},
    {"es", "Espa\xc3\xb1ol (Spanish)", 0},
    {"fa", "\xd9\x81\xd8\xa7\xd8\xb1\xd8\xb3\xdb\x8c (Persian)", 1},
    {"fr", "Fran\xc3\xa7" "ais (French)", 0},
    {"he", "\xd7\xa2\xd7\x91\xd7\xa8\xd7\x99\xd7\xaa (Hebrew)", 1},
    {"hy", "\xd5\x80\xd5\xa1\xd5\xb5\xd5\xa5\xd6\x80\xd5\xa5\xd5\xb6 (Armenian)", 0},
    {"id", "Bahasa Indonesia (Indonesian)", 0},
    {"it", "Italiano (Italian)", 0},
    {"ja", "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e (Japanese)", 0},
    {"ko", "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4 (Korean)", 0},
    {"pl", "Polski (Polish)", 0},
    {"pt_BR", "Portugu\xc3\xaas do Brasil (Portuguese, Brazil)", 0},
    {"pt_PT", "Portugu\xc3\xaas (Portuguese)", 0},
    {"ru", "\xd0\xa0\xd1\x83\xd1\x81\xd1\x81\xd0\xba\xd0\xb8\xd0\xb9 (Russian)", 0},
    {"sq", "Shqip (Albanian)", 0},
    {"sv", "Svenska (Swedish)", 0},
    {"tr", "T\xc3\xbcrk\xc3\xa7" "e (Turkish)", 0},
    {"uk", "\xd0\xa3\xd0\xba\xd1\x80\xd0\xb0\xd1\x97\xd0\xbd\xd1\x81\xd1\x8c\xd0\xba\xd0\xb0 (Ukrainian)", 0},
    {"vi", "Ti\xe1\xba\xbfng Vi\xe1\xbb\x87t (Vietnamese)", 0},
    {"zh", "\xe7\xae\x80\xe4\xbd\x93\xe4\xb8\xad\xe6\x96\x87 (Chinese)", 0},
    {"zh_TW", "\xe7\xb9\x81\xe9\xab\x94\xe4\xb8\xad\xe6\x96\x87 (Chinese, Taiwan)", 0},
};

size_t xxwidgets_tr_language_count(void)
{
    return sizeof(languages) / sizeof(languages[0]);
}
const xxwidgets_tr_language *xxwidgets_tr_language_at(size_t index)
{
    return index < xxwidgets_tr_language_count() ? &languages[index] : NULL;
}
const xxwidgets_tr_language *xxwidgets_tr_language_find(const char *code)
{
    size_t i;
    for (i = 0; code && i < xxwidgets_tr_language_count(); ++i)
        if (!strcmp(languages[i].code, code)) return &languages[i];
    return NULL;
}

/* Locale tags are ASCII; the C library's own classes follow the locale. */
static int is_alpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
static char to_case(char c, int upper)
{
    if (upper && c >= 'a' && c <= 'z') return (char)(c - 'a' + 'A');
    if (!upper && c >= 'A' && c <= 'Z') return (char)(c - 'A' + 'a');
    return c;
}

const char *xxwidgets_tr_match(const char *tag, int (*has)(const char *code, void *user), void *user, int *english)
{
    char code[9] = "", region[4] = "", full[16];
    const char *choices[3] = {NULL, NULL, NULL};
    int hant = 0, taiwan;
    size_t i, n = 0;
    if (english) *english = 0;
    if (!tag || !has) return NULL;
    while (is_alpha(*tag) && n + 1 < sizeof(code)) code[n++] = to_case(*tag++, 0);
    code[n] = 0;
    /* A language is two or three letters, ended by a subtag, an encoding or a modifier. */
    if (n < 2 || n > 3 || (*tag && !strchr("-_.@", *tag))) return NULL;
    while (*tag == '-' || *tag == '_') {
        char part[9];
        size_t m = 0;
        ++tag;
        while ((is_alpha(*tag) || (*tag >= '0' && *tag <= '9')) && m + 1 < sizeof(part)) part[m++] = to_case(*tag++, 1);
        part[m] = 0;
        if (m == 4 && !strcmp(part, "HANT")) hant = 1;
        else if ((m == 2 || m == 3) && !region[0]) memcpy(region, part, m + 1);
    }
    if (!strcmp(code, "en")) {
        if (english) *english = 1;
        return NULL;
    }
    /* Names older systems still use. */
    if (!strcmp(code, "iw")) memcpy(code, "he", sizeof("he"));
    else if (!strcmp(code, "in")) memcpy(code, "id", sizeof("id"));
    snprintf(full, sizeof(full), "%s%s%s", code, region[0] ? "_" : "", region);
    if (!strcmp(code, "zh")) {
        taiwan = hant || !strcmp(region, "TW") || !strcmp(region, "HK") || !strcmp(region, "MO");
        choices[0] = taiwan ? "zh_TW" : "zh";
        choices[1] = taiwan ? "zh" : NULL;
    } else if (!strcmp(code, "pt")) {
        /* Bare "pt" is Brazil's, as in QLocale; other countries write as in Portugal. */
        int brazil = !region[0] || !strcmp(region, "BR");
        choices[0] = brazil ? "pt_BR" : "pt_PT";
        choices[1] = brazil ? "pt_PT" : "pt_BR";
    } else {
        choices[0] = full;
        choices[1] = code;
    }
    for (i = 0; i < 3 && choices[i]; ++i) {
        const xxwidgets_tr_language *language = xxwidgets_tr_language_find(choices[i]);
        if (language && has(language->code, user)) return language->code;
    }
    return NULL;
}

void xxwidgets_tr_system_languages(char *text, size_t capacity)
{
    if (!text || !capacity) return;
    text[0] = 0;
#ifdef _WIN32
    {
        /* Windows Vista and later; looked up so that older systems still start. */
        typedef BOOL(WINAPI * preferred_fn)(DWORD, PULONG, PWSTR, PULONG);
        union {
            FARPROC address;
            preferred_fn call;
        } preferred;
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        ULONG count = 0, size = 0;
        wchar_t *wide = NULL;
        size_t used = 0;
        preferred.address = kernel ? GetProcAddress(kernel, "GetUserPreferredUILanguages") : NULL;
        if (preferred.address && preferred.call(8 /* MUI_LANGUAGE_NAME */, &count, NULL, &size) && size) wide = (wchar_t *)calloc(size, sizeof(*wide));
        if (wide && preferred.call(8, &count, wide, &size)) {
            const wchar_t *p;
            for (p = wide; *p; p += wcslen(p) + 1) {
                char one[LOCALE_NAME_MAX_LENGTH];
                int length = WideCharToMultiByte(CP_UTF8, 0, p, -1, one, (int)sizeof(one), NULL, NULL);
                if (length <= 1) continue;
                if (used + (size_t)length + 1 > capacity) break;
                if (used) text[used++] = ',';
                memcpy(text + used, one, (size_t)length);
                used += (size_t)length - 1;
            }
        }
        free(wide);
    }
#else
#ifdef __APPLE__
    {
        CFArrayRef list = CFLocaleCopyPreferredLanguages();
        size_t used = 0;
        CFIndex i;
        for (i = 0; list && i < CFArrayGetCount(list); ++i) {
            char one[64];
            size_t length;
            if (!CFStringGetCString((CFStringRef)CFArrayGetValueAtIndex(list, i), one, sizeof(one), kCFStringEncodingUTF8)) continue;
            length = strlen(one);
            if (used + length + 2 > capacity) break;
            if (used) text[used++] = ',';
            memcpy(text + used, one, length + 1);
            used += length;
        }
        if (list) CFRelease(list);
        if (used) return;
    }
#endif
    {
        /* gettext's order: LANGUAGE is a list that refines the locale, except "C". */
        static const char *const names[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
        const char *locale = NULL, *list = getenv("LANGUAGE"), *chosen;
        size_t i;
        for (i = 0; i < 3 && (!locale || !locale[0]); ++i) locale = getenv(names[i]);
        chosen = locale ? locale : "";
        if (list && list[0] && strcmp(chosen, "POSIX") && strcmp(chosen, "C") && strncmp(chosen, "C.", 2)) chosen = list;
        snprintf(text, capacity, "%s", chosen);
        for (i = 0; text[i]; ++i)
            if (text[i] == ':') text[i] = ',';
    }
#endif
}

static char *join(const char *directory, const char *separator, const char *name, const char *suffix)
{
    size_t length = strlen(directory) + strlen(separator) + strlen(name) + strlen(suffix) + 1;
    char *path = (char *)malloc(length);
    if (path) snprintf(path, length, "%s%s%s%s", directory, separator, name, suffix);
    return path;
}

static int is_directory(const char *path)
{
#ifdef _WIN32
    wchar_t *wide = xx_str_utf8_to_unicode(path);
    DWORD attributes = wide ? GetFileAttributesW(wide) : INVALID_FILE_ATTRIBUTES;
    xx_str_wfree(wide);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat info;
    return !stat(path, &info) && S_ISDIR(info.st_mode);
#endif
}

/* The folder of the running program, malloc'd. */
static char *program_directory(void)
{
    char *path = NULL, *end;
#ifdef _WIN32
    DWORD capacity = 260, length = 0;
    wchar_t *wide = NULL;
    char *utf8;
    while (capacity <= 32768) {
        wchar_t *grown = (wchar_t *)realloc(wide, (size_t)capacity * sizeof(*wide));
        if (!grown) break;
        wide = grown;
        length = GetModuleFileNameW(NULL, wide, capacity);
        if (!length || length < capacity) break;
        length = 0;
        capacity *= 2;
    }
    utf8 = length ? xx_str_unicode_to_utf8(wide) : NULL;
    free(wide);
    if (utf8) path = join(utf8, "", "", "");
    xx_str_free(utf8);
    for (end = path; end && *end; ++end)
        if (*end == '\\') *end = '/';
#elif defined(__APPLE__)
    uint32_t size = 0;
    char *raw;
    (void)_NSGetExecutablePath(NULL, &size);
    raw = (char *)malloc((size_t)size + 1);
    if (raw && !_NSGetExecutablePath(raw, &size)) path = realpath(raw, NULL);
    free(raw);
#else
    size_t capacity = 256;
    while (capacity <= 65536) {
        char *grown = (char *)realloc(path, capacity);
        ssize_t length;
        if (!grown) break;
        path = grown;
        path[0] = 0;
        length = readlink("/proc/self/exe", path, capacity);
        if (length < 0) break;
        if ((size_t)length < capacity) {
            path[length] = 0;
            break;
        }
        path[0] = 0;
        capacity *= 2;
    }
#endif
    end = path ? strrchr(path, '/') : NULL;
    if (!end) {
        free(path);
        return NULL;
    }
    *end = 0;
    return path;
}

char *xxwidgets_tr_directory(const char *application, const char *folder, const char *fallback)
{
    static const char *const places[] = {"/", "/../Resources/", "/../share/"};
    char *program = program_directory(), *path = NULL;
    size_t i;
    if (!folder) folder = "translations";
    for (i = 0; program && i < 3; ++i) {
        if (i < 2) path = join(program, places[i], folder, "");
        else {
            char *share = application && application[0] ? join(program, places[i], application, "/") : NULL;
            path = share ? join(share, "", folder, "") : NULL;
            free(share);
        }
        if (path && is_directory(path)) break;
        free(path);
        path = NULL;
    }
    free(program);
    if (!path && fallback && is_directory(fallback)) path = join(fallback, "", "", "");
    return path;
}

char *xxwidgets_tr_catalog(const char *directory, const char *prefix, const char *code)
{
    char *base, *path;
    xx_io_device *file;
    if (!directory || !directory[0] || !xxwidgets_tr_language_find(code)) return NULL;
    base = join(directory, "/", prefix ? prefix : "", "");
    path = base ? join(base, "", code, ".po") : NULL;
    free(base);
    if (!path) return NULL;
    file = is_directory(path) ? NULL : xx_io_file_open(path, "rb");
    if (!file) {
        free(path);
        return NULL;
    }
    xx_io_close(file);
    return path;
}

typedef struct catalog_search {
    const char *directory, *prefix;
    char *path;
} catalog_search;

static int has_catalog(const char *code, void *user)
{
    catalog_search *search = (catalog_search *)user;
    search->path = xxwidgets_tr_catalog(search->directory, search->prefix, code);
    return search->path != NULL;
}

char *xxwidgets_tr_setting_catalog(const char *directory, const char *prefix, const char *setting, const char *system_languages)
{
    catalog_search search = {directory, prefix, NULL};
    char list[1024];
    const char *tag;
    if (setting && setting[0] && strcmp(setting, XXWIDGETS_TR_SYSTEM)) {
        return strcmp(setting, XXWIDGETS_TR_ENGLISH) ? xxwidgets_tr_catalog(directory, prefix, setting) : NULL;
    }
    if (!system_languages) {
        xxwidgets_tr_system_languages(list, sizeof(list));
        system_languages = list;
    }
    for (tag = system_languages; *tag;) {
        size_t length = strcspn(tag, ",");
        char one[64];
        int english = 0;
        while (length && *tag == ' ') {
            ++tag;
            --length;
        }
        if (length && length < sizeof(one)) {
            memcpy(one, tag, length);
            one[length] = 0;
            if (xxwidgets_tr_match(one, has_catalog, &search, &english)) return search.path;
            if (english) return NULL;
        }
        tag += length;
        if (*tag == ',') ++tag;
    }
    return NULL;
}
