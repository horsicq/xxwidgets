/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#if !defined(_WIN32) && !defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700 /* realpath */
#endif
#include "xxwidgets_memory_map_internal.h"
#include "xxwidgets/xxwidgets_disk_write.h"
#include "xxwidgets_internal.h"
#include "xxfclib/io/xx_io.h"
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <wchar.h>
#else
#include <sys/stat.h>
#endif

/* Public exports create files exclusively, including the manifest. A failed operation
 * removes only files that this operation successfully created. */
static xxwidgets_status export_ready(xxwidgets_memory_map *view, xxwidgets_widget **table)
{
    *table = xxwidgets_memory_map_control(view, XXWIDGETS_MEMORY_MAP_TABLE);
    if (!*table) return XXWIDGETS_INVALID_ARGUMENT;
    if ((*table)->app->dispatch_depth || (*table)->app->polling || (*table)->app->syncing) return XXWIDGETS_BUSY;
    return XXWIDGETS_OK;
}

static int valid_path(const char *path)
{
    return path && path[0] && xxwidgets_valid_utf8(path);
}

#ifdef _WIN32
static wchar_t *wide_path(const char *path)
{
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    wchar_t *wide = count ? malloc((size_t)count * sizeof(*wide)) : NULL;
    if (wide) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, count);
    return wide;
}

static wchar_t *absolute_path(const char *path)
{
    wchar_t *wide = wide_path(path), *absolute = NULL;
    DWORD count;
    if (!wide) return NULL;
    count = GetFullPathNameW(wide, 0, NULL, NULL);
    if (count) {
        absolute = malloc((size_t)count * sizeof(*absolute));
        if (absolute) {
            DWORD length = GetFullPathNameW(wide, count, absolute, NULL);
            if (!length || length >= count) {
                free(absolute);
                absolute = NULL;
            }
        }
    }
    free(wide);
    return absolute;
}
#endif

static int same_path(const char *a, const char *b)
{
    if (!valid_path(a) || !valid_path(b)) return 0;
#ifdef _WIN32
    {
        wchar_t *left = absolute_path(a), *right = absolute_path(b);
        int same = left && right ? !_wcsicmp(left, right) : !strcmp(a, b);
        free(left);
        free(right);
        return same;
    }
#else
    /* Existing destinations cannot be opened with wbx, including aliases of
     * the source. Comparing inode identities also gives a useful early error. */
    {
        struct stat left, right;
        return !strcmp(a, b) || (!stat(a, &left) && !stat(b, &right) && left.st_dev == right.st_dev && left.st_ino == right.st_ino);
    }
#endif
}

static int source_path(xxwidgets_memory_map *view, xx_io_device *source, const char *path)
{
    xxwidgets_widget *label = xxwidgets_memory_map_control(view, XXWIDGETS_MEMORY_MAP_PATH);
    return same_path(source ? xx_io_source_path(source) : NULL, path) || same_path(label ? label->text : NULL, path);
}

static int directory_exists(const char *path)
{
#ifdef _WIN32
    wchar_t *wide = wide_path(path);
    DWORD attributes = wide ? GetFileAttributesW(wide) : INVALID_FILE_ATTRIBUTES;
    free(wide);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat info;
    return !stat(path, &info) && S_ISDIR(info.st_mode);
#endif
}

static char *join_path(const char *directory, const char *name)
{
    size_t a = strlen(directory), b = strlen(name);
    char *path;
    if (a > SIZE_MAX - b - 2) return NULL;
    path = malloc(a + b + 2);
    if (!path) return NULL;
    memcpy(path, directory, a);
#ifdef _WIN32
    if (a && directory[a - 1] != '/' && directory[a - 1] != '\\') path[a++] = '\\';
#else
    if (a && directory[a - 1] != '/') path[a++] = '/';
#endif
    memcpy(path + a, name, b + 1);
    return path;
}

typedef struct map_export_row {
    xxwidgets_memory_map_record record;
    size_t model;
    char name[513];
} map_export_row;
typedef struct map_export_job {
    map_export_row *rows;
    size_t count;
    xx_io_device *source;
    const char *path;
    char *source_name, *label_name;
    uint64_t bytes, total, files, file_total;
    int bytes_known;
    int replace_report, backup, qt_manifest;
    const char *save_error;
    xx_pd_struct *progress;
    xxwidgets_disk_write_reporter *reporter;
} map_export_job;

static void free_snapshot(map_export_job *job)
{
    free(job->rows);
    free(job->source_name);
    free(job->label_name);
}

/* Snapshot table/filter state on the UI thread. Workers receive no widget
 * pointer and borrow only the source, held exclusively by the modal host. */
static xxwidgets_status snapshot(map_export_job *job, xxwidgets_memory_map *view, xxwidgets_widget *table, size_t index)
{
    size_t count = index == SIZE_MAX ? xxwidgets_tabular_rows(table) : 1;
    xxwidgets_widget *label = xxwidgets_memory_map_control(view, XXWIDGETS_MEMORY_MAP_PATH);
    const char *input = job->source ? xx_io_source_path(job->source) : NULL;
    job->rows = calloc(count ? count : 1, sizeof(*job->rows));
    job->source_name = xxwidgets_strdup(input ? input : "");
    job->label_name = xxwidgets_strdup(label && label->text ? label->text : "");
    if (!job->rows || !job->source_name || !job->label_name) return XXWIDGETS_OUT_OF_MEMORY;
    for (size_t shown = 0; shown < count; ++shown) {
        map_export_row *row = job->rows + shown;
        xxwidgets_status status;
        row->model = index == SIZE_MAX ? xxwidgets_tabular_model_row(table, shown) : index;
        status = xxwidgets_memory_map_table_get_row(table, row->model, &row->record);
        if (status != XXWIDGETS_OK) return status;
        snprintf(row->name, sizeof(row->name), "%s", row->record.name ? row->record.name : "");
        row->record.name = row->name;
        row->record.type = NULL;
        ++job->count;
    }
    return XXWIDGETS_OK;
}

static int job_source_path(const map_export_job *job, const char *path)
{
    return same_path(job->source_name, path) || same_path(job->label_name, path);
}

static int write_bytes(map_export_job *job, xx_io_device *destination, const void *bytes, size_t length)
{
    const unsigned char *data = bytes;
    while (length) {
        size_t chunk = length > 65536 ? 65536 : length;
        ssize_t written;
        if (xx_pd_is_stopped(job->progress)) return 0;
        written = xx_io_write(destination, data, chunk);
        if (written <= 0 || (size_t)written > chunk || (uint64_t)written > UINT64_MAX - job->bytes) return 0;
        job->bytes += (uint64_t)written;
        (void)xxwidgets_disk_write_set_bytes(job->reporter, job->bytes, job->total, job->bytes_known);
        data += written;
        length -= (size_t)written;
    }
    return 1;
}

static int write_text(map_export_job *job, xx_io_device *destination, const char *text)
{
    return write_bytes(job, destination, text, strlen(text));
}

static int write_escaped_cell(map_export_job *job, xx_io_device *destination, const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        char escaped[5];
        const char *chunk = escaped;
        size_t length = 1;
        if (*p == '\t') {
            chunk = "\\t";
            length = 2;
        } else if (*p == '\r') {
            chunk = "\\r";
            length = 2;
        } else if (*p == '\n') {
            chunk = "\\n";
            length = 2;
        } else if (*p == '\\') {
            chunk = "\\\\";
            length = 2;
        } else if (*p < 32 || *p == 127) {
            snprintf(escaped, sizeof(escaped), "\\x%02x", *p);
            length = 4;
        } else escaped[0] = (char)*p;
        if (!write_bytes(job, destination, chunk, length)) return 0;
        ++p;
    }
    return 1;
}

static void hex_number(char *out, uint64_t value, int absent)
{
    if (absent) out[0] = 0;
    else snprintf(out, 32, value <= UINT32_MAX ? "%08" PRIx64 : "%016" PRIx64, value);
}

#ifdef _WIN32
/* Different spellings, including DOS short names, can denote the same file. */
static int file_identity(const char *path, BY_HANDLE_FILE_INFORMATION *info)
{
    wchar_t *wide = wide_path(path);
    HANDLE file;
    int ok;
    if (!wide) return 0;
    file = CreateFileW(wide, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    free(wide);
    if (file == INVALID_HANDLE_VALUE) return 0;
    ok = GetFileInformationByHandle(file, info);
    CloseHandle(file);
    return ok;
}
#endif

static int report_source_path(const map_export_job *job, const char *path)
{
    if (job_source_path(job, path)) return 1;
#ifdef _WIN32
    BY_HANDLE_FILE_INFORMATION target, source;
    if (file_identity(path, &target)) {
        const char *names[] = {job->source_name, job->label_name};
        for (size_t i = 0; i < 2; ++i)
            if (names[i][0] && file_identity(names[i], &source) && target.dwVolumeSerialNumber == source.dwVolumeSerialNumber &&
                target.nFileIndexHigh == source.nFileIndexHigh && target.nFileIndexLow == source.nFileIndexLow) return 1;
    }
#endif
    return 0;
}

static xxwidgets_status write_report(map_export_job *job, xx_io_device *destination)
{
    xxwidgets_status status = XXWIDGETS_OK;
    if (!write_text(job, destination, "Offset\tAddress\tSize\tName\n")) status = XXWIDGETS_PLATFORM_ERROR;
    for (size_t shown = 0; status == XXWIDGETS_OK && shown < job->count; ++shown) {
        xxwidgets_memory_map_record row = job->rows[shown].record;
        char offset[32], address[32], size[32], numbers[100];
        hex_number(offset, (uint64_t)row.offset, row.offset < 0 || (row.flags & XXWIDGETS_MEMORY_MAP_VIRTUAL));
        hex_number(address, row.address, row.address == XXWIDGETS_MEMORY_MAP_INVALID_ADDRESS);
        hex_number(size, row.size, 0);
        snprintf(numbers, sizeof(numbers), "%s\t%s\t%s\t", offset, address, size);
        if (!write_text(job, destination, numbers) || !write_escaped_cell(job, destination, row.name) || !write_text(job, destination, "\n"))
            status = XXWIDGETS_PLATFORM_ERROR;
    }
    if (xx_io_close(destination)) status = XXWIDGETS_PLATFORM_ERROR;
    return status;
}

static xxwidgets_status save_worker(void *user, xx_pd_struct *progress, xxwidgets_disk_write_reporter *reporter)
{
    map_export_job *job = user;
    xx_io_device *destination = NULL;
    xxwidgets_status status;
    char *temporary = NULL;
    job->progress = progress;
    job->reporter = reporter;
    if (xx_pd_is_stopped(progress)) return XXWIDGETS_UNAVAILABLE;
    (void)xxwidgets_disk_write_set_file(reporter, job->path, 0, 1, 1);
    if (job->replace_report) {
        size_t length = strlen(job->path);
        if (length > SIZE_MAX - 32 || !(temporary = malloc(length + 32))) return XXWIDGETS_OUT_OF_MEMORY;
        if (job->backup) {
            snprintf(temporary, length + 32, "%s.bak", job->path);
            if (report_source_path(job, temporary)) {
                job->save_error = XXW_N_("Cannot back up the report over the source file.");
                free(temporary);
                return XXWIDGETS_INVALID_ARGUMENT;
            }
        }
        for (unsigned attempt = 0; attempt < 32 && !destination; ++attempt) {
            snprintf(temporary, length + 32, "%s.xxwidgets-%u.tmp", job->path, attempt);
            destination = xx_io_file_open(temporary, "wbx");
        }
    } else destination = xx_io_file_open(job->path, "wbx");
    if (!destination) {
        job->save_error = temporary ? XXW_N_("Cannot create a temporary report beside the destination.") : XXW_N_("Cannot create the memory map report.");
        free(temporary);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    status = write_report(job, destination);
    if (status != XXWIDGETS_OK) job->save_error = XXW_N_("Cannot write or close the memory map report.");
    if (status == XXWIDGETS_OK && temporary && job->backup && !xx_pd_is_stopped(progress)) {
        xxwidgets_app policy = {0};
        policy.save_backup = job->backup;
        status = xxwidgets_backup_destination(&policy, job->path);
        if (status != XXWIDGETS_OK) job->save_error = XXW_N_("Cannot back up the previous memory map report.");
    }
    if (xx_pd_is_stopped(progress)) status = XXWIDGETS_UNAVAILABLE;
    if (status == XXWIDGETS_OK && temporary && !xx_io_file_replace_a(temporary, job->path, true)) {
        status = XXWIDGETS_PLATFORM_ERROR;
        job->save_error = XXW_N_("Cannot replace the memory map report. Check file permissions or close it in other applications.");
    }
    if (status != XXWIDGETS_OK) (void)xx_io_file_remove_a(temporary ? temporary : job->path);
    else {
        (void)xxwidgets_disk_write_set_bytes(reporter, job->bytes, job->bytes, 1);
        (void)xxwidgets_disk_write_set_file(reporter, job->path, 1, 1, 1);
    }
    free(temporary);
    return status;
}

static xxwidgets_status save_report(xxwidgets_memory_map *view, xx_io_device *source, const char *path, int confirmed, const char **error)
{
    xxwidgets_widget *table;
    map_export_job job = {0};
    xxwidgets_status status = export_ready(view, &table);
    if (status != XXWIDGETS_OK) return status;
    if (!valid_path(path)) return XXWIDGETS_INVALID_ARGUMENT;
    job.path = path;
    job.source = source;
    job.replace_report = confirmed && xx_io_file_exists_a(path);
    job.backup = table->app->save_backup;
    status = snapshot(&job, view, table, SIZE_MAX);
    if (status == XXWIDGETS_OK && report_source_path(&job, path)) {
        job.save_error = XXW_N_("Choose a different report name. The source file cannot be replaced.");
        status = XXWIDGETS_INVALID_ARGUMENT;
    }
    if (status == XXWIDGETS_OK) status = xxwidgets_disk_write_run(table->parent, "Saving Memory Map", path, save_worker, &job, NULL);
    if (error) *error = job.save_error;
    free_snapshot(&job);
    return status;
}

xxwidgets_status xxwidgets_memory_map_save(xxwidgets_memory_map *view, const char *path)
{
    return save_report(view, NULL, path, 0, NULL);
}

xxwidgets_status xxwidgets_memory_map_save_confirmed(xxwidgets_memory_map *view, xx_io_device *source, const char *path, const char **error)
{
    return save_report(view, source, path, 1, error);
}

static xxwidgets_status dump_range(map_export_job *job, const xxwidgets_memory_map_record *row, const char *path, xx_io_device *destination)
{
    unsigned char buffer[65536];
    uint64_t position = 0;
    xxwidgets_status status = XXWIDGETS_OK;
    if (row->offset < 0 || (row->flags & XXWIDGETS_MEMORY_MAP_VIRTUAL) || row->size > INT64_MAX || !xx_io_check(job->source, row->offset, (int64_t)row->size) ||
        xx_pd_is_stopped(job->progress))
        status = XXWIDGETS_UNAVAILABLE;
    /* Dump all already owns an exclusively created file. Single-file Dump
     * has an explicit destination and never tries alternate names. */
    if (!destination) {
        if (status != XXWIDGETS_OK) return status;
        destination = xx_io_file_open(path, "wbx");
        if (!destination) return XXWIDGETS_PLATFORM_ERROR;
    }
    while (status == XXWIDGETS_OK && position < row->size) {
        size_t length = row->size - position < sizeof(buffer) ? (size_t)(row->size - position) : sizeof(buffer);
        if (xx_pd_is_stopped(job->progress) || !xx_io_read_at(job->source, row->offset + (int64_t)position, buffer, length) ||
            !write_bytes(job, destination, buffer, length)) {
            status = XXWIDGETS_PLATFORM_ERROR;
            break;
        }
        position += length;
    }
    if (xx_io_close(destination)) status = XXWIDGETS_PLATFORM_ERROR;
    if (xx_pd_is_stopped(job->progress)) status = XXWIDGETS_UNAVAILABLE;
    if (status != XXWIDGETS_OK) (void)xx_io_file_remove_a(path);
    return status;
}

static xxwidgets_status dump_worker(void *user, xx_pd_struct *progress, xxwidgets_disk_write_reporter *reporter)
{
    map_export_job *job = user;
    xxwidgets_status status;
    job->progress = progress;
    job->reporter = reporter;
    job->total = job->rows[0].record.size;
    job->bytes_known = 1;
    (void)xxwidgets_disk_write_set_bytes(reporter, 0, job->total, 1);
    (void)xxwidgets_disk_write_set_file(reporter, job->path, 0, 1, 1);
    status = dump_range(job, &job->rows[0].record, job->path, NULL);
    if (status == XXWIDGETS_OK) (void)xxwidgets_disk_write_set_file(reporter, job->path, 1, 1, 1);
    return status;
}

xxwidgets_status xxwidgets_memory_map_dump(xxwidgets_memory_map *view, xx_io_device *source, size_t row_index, const char *path)
{
    xxwidgets_widget *table;
    map_export_job job = {0};
    xxwidgets_status status = export_ready(view, &table);
    if (status != XXWIDGETS_OK) return status;
    if (!source || !valid_path(path) || source_path(view, source, path)) return XXWIDGETS_INVALID_ARGUMENT;
    /* Selections and public table getters use model indexes. */
    if (xxwidgets_tabular_display_row(table, row_index) == SIZE_MAX) return XXWIDGETS_UNAVAILABLE;
    job.source = source;
    job.path = path;
    status = snapshot(&job, view, table, row_index);
    if (status == XXWIDGETS_OK) status = xxwidgets_disk_write_run(table->parent, "Dumping memory region", path, dump_worker, &job, NULL);
    free_snapshot(&job);
    return status;
}

static void safe_name(char *destination, const char *name)
{
    size_t used = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p && used < 80; ++p)
        destination[used++] = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.' ? (char)*p : '_';
    while (used && destination[used - 1] == '.') --used;
    if (!used) {
        memcpy(destination, "region", 6);
        used = 6;
    }
    destination[used] = 0;
    /* Every leaf also has a numeric index prefix, so CON/AUX/COM1 etc. can
     * never become a reserved device leaf; separators/ADS are replaced above. */
}

/* Keep the original leaf when possible. Only a successful exclusive open
 * transfers ownership to the caller, including for rollback. */
static xxwidgets_status create_output(map_export_job *job, const char *stem, const char *extension, char leaf[200], char **path, xx_io_device **file)
{
    for (unsigned suffix = 0; suffix < 10000; ++suffix) {
        char *candidate;
        if (xx_pd_is_stopped(job->progress)) return XXWIDGETS_UNAVAILABLE;
        if (suffix) snprintf(leaf, 200, "%s_%u%s", stem, suffix, extension);
        else snprintf(leaf, 200, "%s%s", stem, extension);
        candidate = join_path(job->path, leaf);
        if (!candidate) return XXWIDGETS_OUT_OF_MEMORY;
        if (!xx_io_file_exists_a(candidate) && !job_source_path(job, candidate)) {
            *file = xx_io_file_open(candidate, "wbx");
            if (*file) {
                *path = candidate;
                return XXWIDGETS_OK;
            }
            /* Another export may have taken this name since the check.
             * A failure with no competing file is an I/O error. */
            if (!xx_io_file_exists_a(candidate)) {
                free(candidate);
                job->save_error = XXW_N_("Cannot create an output file. Check the destination folder.");
                return XXWIDGETS_PLATFORM_ERROR;
            }
        }
        free(candidate);
    }
    job->save_error = XXW_N_("All output names are in use. Choose another folder.");
    return XXWIDGETS_UNAVAILABLE;
}

/* Qt opens filename directly, relative to the reader's working directory.
 * Resolve the output directory once for both creation and serialization. */
static char *absolute_directory(const char *directory)
{
#ifdef _WIN32
    wchar_t *wide = absolute_path(directory);
    xxwidgets_status status;
    char *result = wide ? xxwidgets_combo_wide_utf8(wide, wcslen(wide), &status) : NULL;
    free(wide);
    return result;
#else
    return realpath(directory, NULL);
#endif
}

/* The generated leaf is ASCII, but the folder may contain arbitrary UTF-8.
 * Escape only JSON special characters and stream runs without a path limit. */
static int write_json_path(map_export_job *job, xx_io_device *file, const char *path)
{
    const char *start = path;
    for (const char *p = path; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c == '"' || c == '\\' || c < 32) {
            char escaped[7];
            if (c < 32) snprintf(escaped, sizeof(escaped), "\\u%04x", (unsigned)c);
            else snprintf(escaped, sizeof(escaped), "\\%c", c);
            if (!write_bytes(job, file, start, (size_t)(p - start)) || !write_text(job, file, escaped)) return 0;
            start = p + 1;
        }
    }
    return write_text(job, file, start);
}

static int write_manifest_row(map_export_job *job, xx_io_device *manifest, const map_export_row *row, const char *path, const char *leaf)
{
    char json[400];
    if (job->files > 1 && !write_text(job, manifest, ",\n")) return 0;
    if (job->qt_manifest) {
        /* Preserve the full integer tokens for QJsonValue::toVariant().toLongLong(). */
        snprintf(json, sizeof(json), "  {\"offset\": %" PRId64 ", \"size\": %" PRIu64 ", \"filename\": \"", row->record.offset, row->record.size);
        return write_text(job, manifest, json) && write_json_path(job, manifest, path) && write_text(job, manifest, "\"}");
    }
    snprintf(json, sizeof(json), "    {\"index\": %zu, \"offset\": \"%016" PRIx64 "\", \"size\": \"%016" PRIx64 "\", \"file\": \"%s\"}",
             row->model, (uint64_t)row->record.offset, row->record.size, leaf);
    return write_text(job, manifest, json);
}

static int include_region(const map_export_job *job, const xxwidgets_memory_map_record *row)
{
    /* The Qt reader rejects records with nonpositive sizes. */
    return row->offset >= 0 && !(row->flags & XXWIDGETS_MEMORY_MAP_VIRTUAL) && (!job->qt_manifest || row->size);
}

static xxwidgets_status dump_all_worker(void *user, xx_pd_struct *progress, xxwidgets_disk_write_reporter *reporter)
{
    map_export_job *job = user;
    const char *directory = job->path;
    xx_io_device *manifest = NULL;
    char *manifest_path = NULL, **created = NULL;
    char leaf[200];
    size_t created_count = 0, count;
    xxwidgets_status status = XXWIDGETS_OK;
    job->progress = progress;
    job->reporter = reporter;
    if (!directory_exists(directory)) return XXWIDGETS_INVALID_ARGUMENT;
    if (xx_pd_is_stopped(progress)) return XXWIDGETS_UNAVAILABLE;
    count = job->count;
    job->file_total = 1;
    for (size_t i = 0; i < count; ++i)
        if (include_region(job, &job->rows[i].record)) ++job->file_total;
    created = calloc(count ? count : 1, sizeof(*created));
    if (!created) return XXWIDGETS_OUT_OF_MEMORY;
    status = create_output(job, "memory-map", ".patch.json", leaf, &manifest_path, &manifest);
    if (status != XXWIDGETS_OK) goto finish;
    (void)xxwidgets_disk_write_set_file(reporter, manifest_path, 0, job->file_total, 1);
    if (!write_text(job, manifest, job->qt_manifest ? "[\n" : "{\n  \"version\": 1,\n  \"regions\": [\n")) {
        status = XXWIDGETS_PLATFORM_ERROR;
        goto finish;
    }
    for (size_t shown = 0; shown < count; ++shown) {
        xxwidgets_memory_map_record row = job->rows[shown].record;
        size_t model = job->rows[shown].model;
        char name[81], stem[160];
        char *path = NULL;
        xx_io_device *destination = NULL;
        if (xx_pd_is_stopped(progress)) {
            status = XXWIDGETS_UNAVAILABLE;
            goto finish;
        }
        if (!include_region(job, &row)) continue;
        safe_name(name, row.name);
        snprintf(stem, sizeof(stem), "%04zu_%016" PRIx64 "_%016" PRIx64 "_%s", model, (uint64_t)row.offset, row.size, name);
        status = create_output(job, stem, ".bin", leaf, &path, &destination);
        if (status != XXWIDGETS_OK) goto finish;
        (void)xxwidgets_disk_write_set_file(reporter, path, job->files, job->file_total, 1);
        status = dump_range(job, &row, path, destination);
        if (status != XXWIDGETS_OK) {
            free(path);
            goto finish;
        }
        created[created_count++] = path;
        ++job->files;
        (void)xxwidgets_disk_write_set_file(reporter, path, job->files, job->file_total, 1);
        if (!write_manifest_row(job, manifest, &job->rows[shown], path, leaf)) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto finish;
        }
    }
    (void)xxwidgets_disk_write_set_file(reporter, manifest_path, job->files, job->file_total, 1);
    if (!write_text(job, manifest, job->qt_manifest ? "\n]\n" : "\n  ]\n}\n")) status = XXWIDGETS_PLATFORM_ERROR;
finish:
    if (manifest) {
        if (xx_io_close(manifest)) status = XXWIDGETS_PLATFORM_ERROR;
        if (xx_pd_is_stopped(progress)) status = XXWIDGETS_UNAVAILABLE;
        if (status != XXWIDGETS_OK) (void)xx_io_file_remove_a(manifest_path);
    }
    if (status == XXWIDGETS_OK) {
        (void)xxwidgets_disk_write_set_bytes(reporter, job->bytes, job->bytes, 1);
        (void)xxwidgets_disk_write_set_file(reporter, manifest_path, job->file_total, job->file_total, 1);
    }
    for (size_t i = 0; i < created_count; ++i) {
        if (status != XXWIDGETS_OK) (void)xx_io_file_remove_a(created[i]);
        free(created[i]);
    }
    free(created);
    free(manifest_path);
    return status;
}

static xxwidgets_status dump_all(xxwidgets_memory_map *view, xx_io_device *source, const char *directory, int qt_manifest, const char **error)
{
    xxwidgets_widget *table;
    map_export_job job = {0};
    char *absolute = NULL;
    xxwidgets_status status = export_ready(view, &table);
    if (status != XXWIDGETS_OK) return status;
    if (!source || !valid_path(directory)) return XXWIDGETS_INVALID_ARGUMENT;
    if (qt_manifest) {
        absolute = absolute_directory(directory);
        if (!valid_path(absolute)) {
            if (error) *error = XXW_N_("Cannot resolve the output folder for the Qt manifest.");
            free(absolute);
            return XXWIDGETS_PLATFORM_ERROR;
        }
    }
    job.source = source;
    job.path = absolute ? absolute : directory;
    job.qt_manifest = qt_manifest;
    status = snapshot(&job, view, table, SIZE_MAX);
    if (status == XXWIDGETS_OK) status = xxwidgets_disk_write_run(table->parent, "Dumping memory regions", job.path, dump_all_worker, &job, NULL);
    if (error) *error = job.save_error;
    free_snapshot(&job);
    free(absolute);
    return status;
}

xxwidgets_status xxwidgets_memory_map_dump_all(xxwidgets_memory_map *view, xx_io_device *source, const char *directory)
{
    return dump_all(view, source, directory, 0, NULL);
}

xxwidgets_status xxwidgets_memory_map_dump_all_qt(xxwidgets_memory_map *view, xx_io_device *source, const char *directory)
{
    return dump_all(view, source, directory, 1, NULL);
}

xxwidgets_status xxwidgets_memory_map_dump_all_qt_status(xxwidgets_memory_map *view, xx_io_device *source, const char *directory, const char **error)
{
    return dump_all(view, source, directory, 1, error);
}

xxwidgets_status xxwidgets_memory_map_choose_directory(xxwidgets_widget *owner, char **path, int *accepted)
{
    if (!path || !accepted) return XXWIDGETS_INVALID_ARGUMENT;
    *path = NULL;
    *accepted = 0;
    if (!owner || owner->kind != XXWIDGETS_WINDOW) return XXWIDGETS_INVALID_ARGUMENT;
    if (owner->app->dispatch_depth || owner->app->polling || owner->app->syncing || (owner->app->modal_window && owner->app->modal_window != owner))
        return XXWIDGETS_BUSY;
    /* "Dump all" writes into a folder; every native backend has a folder picker. */
    return xxwidgets_file_dialog(owner, XXWIDGETS_FILE_DIALOG_FOLDER, XXW_TR(owner->app, "Dump all memory map regions"), NULL, path, accepted);
}
