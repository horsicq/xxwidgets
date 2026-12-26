/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets/xxwidgets_debugger_session.h"
#include "xxwidgets_debugger/xxwidgets_debugger_arch_internal.h"
#include "xxwidgets_debugger_columns.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEBUGGER_BREAKPOINT_LIMIT 4096u
#define DEBUGGER_INSTRUCTION_TEXT 256u

static int session_valid(const xxwidgets_debugger_session *session)
{
    return session && session->ops && session->ops->abi_version >= XXWIDGETS_DEBUGGER_SESSION_ABI_LEGACY && session->ops->abi_version <= XXWIDGETS_DEBUGGER_SESSION_ABI;
}

uint64_t xxwidgets_debugger_session_range_end(const xxwidgets_debugger_session *session, uint64_t address, int code)
{
    if (!session_valid(session) || session->ops->abi_version < 8 || !session->ops->range_end) return 0;
    uint64_t end = session->ops->range_end(session->context, address, !!code);
    return end > address ? end : 0;
}

static int range_valid(uint64_t address, size_t size)
{
    return !size || (uint64_t)(size - 1u) <= UINT64_MAX - address;
}

static xxwidgets_status session_state_impl(const xxwidgets_debugger_session *session, xxwidgets_debugger_session_state *state, int *provider_failure)
{
    xxwidgets_debugger_session_state staged = XXWIDGETS_DEBUGGER_SESSION_EMPTY;
    xxwidgets_status status;
    if (provider_failure) *provider_failure = 0;
    if (state) *state = XXWIDGETS_DEBUGGER_SESSION_EMPTY;
    if (!session_valid(session) || !state) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->get_state) return XXWIDGETS_UNAVAILABLE;
    status = session->ops->get_state(session->context, &staged);
    if (provider_failure) *provider_failure = status != XXWIDGETS_OK;
    if (status != XXWIDGETS_OK) return status;
    if (staged < XXWIDGETS_DEBUGGER_SESSION_EMPTY || staged > XXWIDGETS_DEBUGGER_SESSION_HALTED) return XXWIDGETS_PLATFORM_ERROR;
    *state = staged;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_session_get_state(const xxwidgets_debugger_session *session, xxwidgets_debugger_session_state *state)
{
    return session_state_impl(session, state, NULL);
}

static xxwidgets_status session_target_impl(const xxwidgets_debugger_session *session, uint64_t tid, xxwidgets_debugger_target *target, int *provider_failure)
{
    xxwidgets_debugger_target staged = {0};
    xxwidgets_status status;
    if (provider_failure) *provider_failure = 0;
    if (target) memset(target, 0, sizeof(*target));
    if (!session_valid(session) || !target) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->get_target) return XXWIDGETS_UNAVAILABLE;
    status = session->ops->get_target(session->context, tid, &staged);
    if (provider_failure) *provider_failure = status != XXWIDGETS_OK;
    if (status != XXWIDGETS_OK) return status;
    if (!xxwidgets_debugger_arch_word_size(staged.cpu.arch)) return XXWIDGETS_UNAVAILABLE;
    staged.big_endian = !!staged.big_endian;
    *target = staged;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_session_get_target(const xxwidgets_debugger_session *session, uint64_t tid, xxwidgets_debugger_target *target)
{
    return session_target_impl(session, tid, target, NULL);
}

static xxwidgets_status session_read_impl(const xxwidgets_debugger_session *session, uint64_t address, void *data, size_t size, size_t *done, int *provider_failure)
{
    xxwidgets_status status;
    if (provider_failure) *provider_failure = 0;
    if (done) *done = 0;
    if (!session_valid(session) || !done || (!data && size) || !range_valid(address, size)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->read_memory) return XXWIDGETS_UNAVAILABLE;
    status = session->ops->read_memory(session->context, address, data, size, done);
    if (provider_failure) *provider_failure = status != XXWIDGETS_OK;
    if (*done > size) {
        *done = 0;
        return XXWIDGETS_PLATFORM_ERROR;
    }
    return status;
}

xxwidgets_status xxwidgets_debugger_session_read_memory(const xxwidgets_debugger_session *session, uint64_t address, void *data, size_t size, size_t *done)
{
    return session_read_impl(session, address, data, size, done, NULL);
}

xxwidgets_status xxwidgets_debugger_session_write_memory(const xxwidgets_debugger_session *session, uint64_t address, const void *data, size_t size, size_t *done)
{
    xxwidgets_status status;
    if (done) *done = 0;
    if (!session_valid(session) || !done || (!data && size) || !range_valid(address, size)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->write_memory) return XXWIDGETS_UNAVAILABLE;
    status = session->ops->write_memory(session->context, address, data, size, done);
    if (*done > size) {
        *done = 0;
        return XXWIDGETS_PLATFORM_ERROR;
    }
    return status;
}

static xxwidgets_status session_decode_impl(const xxwidgets_debugger_session *session, uint64_t tid, uint64_t address, char *text, size_t capacity, uint32_t *length,
                                            int *provider_failure)
{
    xxwidgets_status status;
    uint32_t staged = 0;
    if (provider_failure) *provider_failure = 0;
    if (text && capacity) text[0] = 0;
    if (length) *length = 0;
    if (!session_valid(session) || !text || !capacity || !length) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->disassemble) return XXWIDGETS_UNAVAILABLE;
    status = session->ops->disassemble(session->context, tid, address, text, capacity, &staged);
    if (provider_failure) *provider_failure = status != XXWIDGETS_OK;
    if (status == XXWIDGETS_OK && (!staged || staged > 16u || !range_valid(address, staged) || !memchr(text, 0, capacity))) status = XXWIDGETS_PLATFORM_ERROR;
    if (status != XXWIDGETS_OK) {
        text[0] = 0;
        return status;
    }
    *length = staged;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_session_disassemble(const xxwidgets_debugger_session *session, uint64_t tid, uint64_t address, char *text, size_t capacity,
                                                        uint32_t *length)
{
    return session_decode_impl(session, tid, address, text, capacity, length, NULL);
}

xxwidgets_status xxwidgets_debugger_session_list_breakpoints(const xxwidgets_debugger_session *session, xxwidgets_debugger_session_breakpoint *breakpoints,
                                                             size_t capacity, size_t *count)
{
    if (count) *count = 0;
    if (!session_valid(session) || !count || (!breakpoints && capacity) || capacity > SIZE_MAX / sizeof(*breakpoints)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->list_breakpoints) return XXWIDGETS_UNAVAILABLE;
    return session->ops->list_breakpoints(session->context, breakpoints, capacity, count);
}

xxwidgets_status xxwidgets_debugger_session_set_breakpoint(const xxwidgets_debugger_session *session, uint64_t address, uint64_t *id)
{
    return xxwidgets_debugger_session_set_breakpoint_typed(session, XXWIDGETS_DEBUGGER_BREAKPOINT_SOFTWARE, address, id);
}

xxwidgets_status xxwidgets_debugger_session_set_breakpoint_typed(const xxwidgets_debugger_session *session, xxwidgets_debugger_breakpoint_type type, uint64_t address,
                                                                 uint64_t *id)
{
    uint64_t staged = 0;
    xxwidgets_status status;
    if (id) *id = 0;
    if (!session_valid(session) || !id || type < XXWIDGETS_DEBUGGER_BREAKPOINT_SOFTWARE || type >= XXWIDGETS_DEBUGGER_BREAKPOINT_TYPE_COUNT) return XXWIDGETS_INVALID_ARGUMENT;
    if (session->ops->abi_version >= 2 && session->ops->set_breakpoint_typed) status = session->ops->set_breakpoint_typed(session->context, type, address, &staged);
    else if (type == XXWIDGETS_DEBUGGER_BREAKPOINT_SOFTWARE && session->ops->set_breakpoint) status = session->ops->set_breakpoint(session->context, address, &staged);
    else return XXWIDGETS_UNAVAILABLE;
    if (status == XXWIDGETS_OK) *id = staged;
    return status;
}

xxwidgets_status xxwidgets_debugger_session_get_breakpoint_type(const xxwidgets_debugger_session *session, uint64_t id, xxwidgets_debugger_breakpoint_type *type)
{
    xxwidgets_debugger_breakpoint_type staged = XXWIDGETS_DEBUGGER_BREAKPOINT_SOFTWARE;
    xxwidgets_status status;
    if (type) *type = XXWIDGETS_DEBUGGER_BREAKPOINT_SOFTWARE;
    if (!session_valid(session) || !id || !type) return XXWIDGETS_INVALID_ARGUMENT;
    if (session->ops->abi_version < 2 || !session->ops->get_breakpoint_type) return XXWIDGETS_OK;
    status = session->ops->get_breakpoint_type(session->context, id, &staged);
    if (status != XXWIDGETS_OK) return status;
    if (staged < XXWIDGETS_DEBUGGER_BREAKPOINT_SOFTWARE || staged >= XXWIDGETS_DEBUGGER_BREAKPOINT_TYPE_COUNT) return XXWIDGETS_PLATFORM_ERROR;
    *type = staged;
    return XXWIDGETS_OK;
}

static int breakpoint_kind_valid(xxwidgets_debugger_breakpoint_type type, xxwidgets_debugger_breakpoint_access access)
{
    return type >= XXWIDGETS_DEBUGGER_BREAKPOINT_SOFTWARE && type < XXWIDGETS_DEBUGGER_BREAKPOINT_TYPE_COUNT && access >= XXWIDGETS_DEBUGGER_BREAKPOINT_EXECUTE &&
           access <= XXWIDGETS_DEBUGGER_BREAKPOINT_READ_WRITE;
}

xxwidgets_status xxwidgets_debugger_session_get_breakpoint_support(const xxwidgets_debugger_session *session, uint64_t tid, xxwidgets_debugger_breakpoint_type type,
                                                                   xxwidgets_debugger_breakpoint_access access, xxwidgets_debugger_breakpoint_support *support)
{
    xxwidgets_debugger_breakpoint_support staged = {0};
    xxwidgets_status status;
    if (support) memset(support, 0, sizeof(*support));
    if (!session_valid(session) || !support || !breakpoint_kind_valid(type, access)) return XXWIDGETS_INVALID_ARGUMENT;
    if (session->ops->abi_version < 3 || !session->ops->get_breakpoint_support) return XXWIDGETS_UNAVAILABLE;
    status = session->ops->get_breakpoint_support(session->context, tid, type, access, &staged);
    if (status != XXWIDGETS_OK) return status;
    if (staged.sizes & ~15u) return XXWIDGETS_PLATFORM_ERROR;
    if (access == XXWIDGETS_DEBUGGER_BREAKPOINT_EXECUTE) {
        staged.sizes &= 1u;
        if (!staged.sizes) return XXWIDGETS_UNAVAILABLE;
    }
    staged.aligned = !!staged.aligned;
    *support = staged;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_session_list_breakpoint_info(const xxwidgets_debugger_session *session, xxwidgets_debugger_breakpoint_info *output, size_t capacity,
                                                                 size_t *count)
{
    xxwidgets_status status;
    xxwidgets_debugger_session_breakpoint *legacy = NULL;
    if (count) *count = 0;
    if (!session_valid(session) || !count || (!output && capacity) || capacity > SIZE_MAX / sizeof(*output)) return XXWIDGETS_INVALID_ARGUMENT;
    if (session->ops->abi_version >= 3 && session->ops->list_breakpoint_info) return session->ops->list_breakpoint_info(session->context, output, capacity, count);
    if (capacity) {
        legacy = calloc(capacity, sizeof(*legacy));
        if (!legacy) return XXWIDGETS_OUT_OF_MEMORY;
    }
    status = xxwidgets_debugger_session_list_breakpoints(session, legacy, capacity, count);
    if (status == XXWIDGETS_OK)
        for (size_t i = 0; i < *count && i < capacity; ++i) {
            xxwidgets_debugger_breakpoint_type type;
            status = xxwidgets_debugger_session_get_breakpoint_type(session, legacy[i].id, &type);
            if (status != XXWIDGETS_OK) break;
            output[i] = (xxwidgets_debugger_breakpoint_info){legacy[i].id, {legacy[i].address, type, XXWIDGETS_DEBUGGER_BREAKPOINT_EXECUTE, 1}, legacy[i].enabled};
        }
    free(legacy);
    return status;
}

xxwidgets_status xxwidgets_debugger_session_set_breakpoint_spec(const xxwidgets_debugger_session *session, const xxwidgets_debugger_breakpoint_spec *spec, uint64_t *id)
{
    uint64_t staged = 0;
    xxwidgets_status status;
    if (id) *id = 0;
    if (!session_valid(session) || !spec || !id || !breakpoint_kind_valid(spec->type, spec->access) ||
        !(spec->size == 1 || spec->size == 2 || spec->size == 4 || spec->size == 8) || !range_valid(spec->address, spec->size) ||
        (spec->access == XXWIDGETS_DEBUGGER_BREAKPOINT_EXECUTE && spec->size != 1))
        return XXWIDGETS_INVALID_ARGUMENT;
    if (session->ops->abi_version >= 3 && session->ops->set_breakpoint_spec) status = session->ops->set_breakpoint_spec(session->context, spec, &staged);
    else if (spec->access == XXWIDGETS_DEBUGGER_BREAKPOINT_EXECUTE) return xxwidgets_debugger_session_set_breakpoint_typed(session, spec->type, spec->address, id);
    else return XXWIDGETS_UNAVAILABLE;
    if (status == XXWIDGETS_OK) *id = staged;
    return status;
}

static int breakpoint_policy_normalize(const xxwidgets_debugger_breakpoint_policy *input, xxwidgets_debugger_breakpoint_policy *output)
{
    if (!input || input->mode < XXWIDGETS_DEBUGGER_BREAKPOINT_HIT_ALWAYS || input->mode > XXWIDGETS_DEBUGGER_BREAKPOINT_HIT_COUNT ||
        (input->mode == XXWIDGETS_DEBUGGER_BREAKPOINT_HIT_COUNT && !input->count))
        return 0;
    output->mode = input->mode;
    output->count = input->mode == XXWIDGETS_DEBUGGER_BREAKPOINT_HIT_ALWAYS ? 0 : input->mode == XXWIDGETS_DEBUGGER_BREAKPOINT_HIT_ONESHOT ? 1 : input->count;
    return 1;
}

xxwidgets_status xxwidgets_debugger_session_get_breakpoint_policy(const xxwidgets_debugger_session *session, uint64_t id, xxwidgets_debugger_breakpoint_policy *policy,
                                                                  uint64_t *hit_count)
{
    xxwidgets_debugger_breakpoint_policy staged = {0}, normalized = {0};
    uint64_t hits = 0;
    if (policy) memset(policy, 0, sizeof(*policy));
    if (hit_count) *hit_count = 0;
    if (!session_valid(session) || !id || !policy || !hit_count) return XXWIDGETS_INVALID_ARGUMENT;
    if (session->ops->abi_version < 4 || !session->ops->get_breakpoint_policy) return XXWIDGETS_OK;
    xxwidgets_status status = session->ops->get_breakpoint_policy(session->context, id, &staged, &hits);
    if (status != XXWIDGETS_OK) return status;
    if (!breakpoint_policy_normalize(&staged, &normalized)) return XXWIDGETS_PLATFORM_ERROR;
    *policy = normalized;
    *hit_count = hits;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_session_set_breakpoint_with_policy(const xxwidgets_debugger_session *session, const xxwidgets_debugger_breakpoint_spec *spec,
                                                                       const xxwidgets_debugger_breakpoint_policy *policy, uint64_t *id)
{
    xxwidgets_debugger_breakpoint_policy normalized = {0};
    uint64_t staged = 0;
    if (id) *id = 0;
    if (!session_valid(session) || !id || !spec || !breakpoint_policy_normalize(policy, &normalized) || !breakpoint_kind_valid(spec->type, spec->access) ||
        !(spec->size == 1 || spec->size == 2 || spec->size == 4 || spec->size == 8) || !range_valid(spec->address, spec->size) ||
        (spec->access == XXWIDGETS_DEBUGGER_BREAKPOINT_EXECUTE && spec->size != 1))
        return XXWIDGETS_INVALID_ARGUMENT;
    if (session->ops->abi_version < 4 || !session->ops->set_breakpoint_with_policy) {
        if (normalized.mode != XXWIDGETS_DEBUGGER_BREAKPOINT_HIT_ALWAYS) return XXWIDGETS_UNAVAILABLE;
        return xxwidgets_debugger_session_set_breakpoint_spec(session, spec, id);
    }
    xxwidgets_status status = session->ops->set_breakpoint_with_policy(session->context, spec, &normalized, &staged);
    if (status == XXWIDGETS_OK) *id = staged;
    return status;
}

xxwidgets_status xxwidgets_debugger_session_get_software_breakpoint_encodings(const xxwidgets_debugger_session *session, uint64_t tid, uint32_t *mask)
{
    uint32_t staged = 1u << XXWIDGETS_DEBUGGER_SW_DEFAULT;
    if (mask) *mask = 0;
    if (!session_valid(session) || !mask) return XXWIDGETS_INVALID_ARGUMENT;
    if (session->ops->abi_version >= 5 && session->ops->get_software_breakpoint_encodings) {
        xxwidgets_status status = session->ops->get_software_breakpoint_encodings(session->context, tid, &staged);
        if (status != XXWIDGETS_OK) return status;
        if ((staged & ~((1u << (XXWIDGETS_DEBUGGER_SW_HLT + 1)) - 1u)) || !(staged & (1u << XXWIDGETS_DEBUGGER_SW_DEFAULT))) return XXWIDGETS_PLATFORM_ERROR;
    }
    *mask = staged;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_session_get_breakpoint_encoding(const xxwidgets_debugger_session *session, uint64_t id,
                                                                    xxwidgets_debugger_software_encoding *encoding)
{
    xxwidgets_debugger_software_encoding staged = XXWIDGETS_DEBUGGER_SW_DEFAULT;
    if (encoding) *encoding = XXWIDGETS_DEBUGGER_SW_DEFAULT;
    if (!session_valid(session) || !id || !encoding) return XXWIDGETS_INVALID_ARGUMENT;
    if (session->ops->abi_version >= 5 && session->ops->get_breakpoint_encoding) {
        xxwidgets_status status = session->ops->get_breakpoint_encoding(session->context, id, &staged);
        if (status != XXWIDGETS_OK) return status;
        if (staged < XXWIDGETS_DEBUGGER_SW_DEFAULT || staged > XXWIDGETS_DEBUGGER_SW_HLT) return XXWIDGETS_PLATFORM_ERROR;
    }
    *encoding = staged;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_session_set_breakpoint_ex(const xxwidgets_debugger_session *session, const xxwidgets_debugger_breakpoint_spec *spec,
                                                              const xxwidgets_debugger_breakpoint_policy *policy, xxwidgets_debugger_software_encoding encoding,
                                                              uint64_t *id)
{
    xxwidgets_debugger_breakpoint_policy normalized = {0};
    uint64_t staged = 0;
    if (id) *id = 0;
    if (!session_valid(session) || !id || !spec || !breakpoint_policy_normalize(policy, &normalized) || !breakpoint_kind_valid(spec->type, spec->access) ||
        !(spec->size == 1 || spec->size == 2 || spec->size == 4 || spec->size == 8) || !range_valid(spec->address, spec->size) ||
        (spec->access == XXWIDGETS_DEBUGGER_BREAKPOINT_EXECUTE && spec->size != 1) || encoding < XXWIDGETS_DEBUGGER_SW_DEFAULT || encoding > XXWIDGETS_DEBUGGER_SW_HLT ||
        (encoding != XXWIDGETS_DEBUGGER_SW_DEFAULT && spec->type != XXWIDGETS_DEBUGGER_BREAKPOINT_SOFTWARE))
        return XXWIDGETS_INVALID_ARGUMENT;
    if (session->ops->abi_version < 5 || !session->ops->set_breakpoint_ex) {
        if (encoding != XXWIDGETS_DEBUGGER_SW_DEFAULT) return XXWIDGETS_UNAVAILABLE;
        return xxwidgets_debugger_session_set_breakpoint_with_policy(session, spec, &normalized, id);
    }
    xxwidgets_status status = session->ops->set_breakpoint_ex(session->context, spec, &normalized, encoding, &staged);
    if (status == XXWIDGETS_OK) *id = staged;
    return status;
}

xxwidgets_status xxwidgets_debugger_session_remove_breakpoint(const xxwidgets_debugger_session *session, uint64_t id)
{
    if (!session_valid(session)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->remove_breakpoint) return XXWIDGETS_UNAVAILABLE;
    return session->ops->remove_breakpoint(session->context, id);
}

xxwidgets_status xxwidgets_debugger_session_resume(const xxwidgets_debugger_session *session, int pass_exception)
{
    if (!session_valid(session)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->resume) return XXWIDGETS_UNAVAILABLE;
    return session->ops->resume(session->context, !!pass_exception);
}

xxwidgets_status xxwidgets_debugger_session_step(const xxwidgets_debugger_session *session, uint64_t tid)
{
    if (!session_valid(session)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->step) return XXWIDGETS_UNAVAILABLE;
    return session->ops->step(session->context, tid);
}

xxwidgets_status xxwidgets_debugger_session_interrupt(const xxwidgets_debugger_session *session)
{
    if (!session_valid(session)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->interrupt) return XXWIDGETS_UNAVAILABLE;
    return session->ops->interrupt(session->context);
}

xxwidgets_status xxwidgets_debugger_session_poll(const xxwidgets_debugger_session *session, uint32_t timeout_ms, xxwidgets_debugger_session_event *event)
{
    xxwidgets_debugger_session_event staged = {0};
    xxwidgets_status status;
    if (event) memset(event, 0, sizeof(*event));
    if (!session_valid(session) || !event) return XXWIDGETS_INVALID_ARGUMENT;
    if (!session->ops->poll) return XXWIDGETS_UNAVAILABLE;
    status = session->ops->poll(session->context, timeout_ms, &staged);
    if (status != XXWIDGETS_OK) return status;
    if (staged.kind < XXWIDGETS_DEBUGGER_EVENT_NONE || staged.kind > XXWIDGETS_DEBUGGER_EVENT_OTHER || (!staged.data && staged.data_size))
        return XXWIDGETS_PLATFORM_ERROR;
    *event = staged;
    return XXWIDGETS_OK;
}

typedef struct debugger_snapshot {
    const xxwidgets_debugger_view_profile *profile;
    int big_endian;
    int enabled[4];
    xxwidgets_debugger_instruction instructions[XXWIDGETS_DEBUGGER_MAX_INSTRUCTIONS];
    char instruction_bytes[XXWIDGETS_DEBUGGER_MAX_INSTRUCTIONS][49];
    char instruction_text[XXWIDGETS_DEBUGGER_MAX_INSTRUCTIONS][DEBUGGER_INSTRUCTION_TEXT];
    size_t instruction_count;
    xxwidgets_debugger_register_rows registers;
    char register_details[XXWIDGETS_DEBUGGER_REGISTER_ROW_CAPACITY][32];
    const char *register_comments[XXWIDGETS_DEBUGGER_REGISTER_ROW_CAPACITY];
    xxwidgets_debugger_stack_entry stack[XXWIDGETS_DEBUGGER_MAX_STACK];
    char stack_values[XXWIDGETS_DEBUGGER_MAX_STACK][17];
    char stack_comments[XXWIDGETS_DEBUGGER_MAX_STACK][192];
    char *extended_comments[XXWIDGETS_DEBUGGER_MAX_STACK];
    size_t stack_count;
    xxwidgets_stack_origins origins;
    unsigned char memory[XXWIDGETS_DEBUGGER_MAX_MEMORY];
    size_t memory_size;
    uint64_t memory_address;
    unsigned char stack_bytes[XXWIDGETS_DEBUGGER_MAX_STACK * 8u];
    char pane_status[4][160];
    xxwidgets_debugger_session_error first_error;
} debugger_snapshot;

static void capture_error(xxwidgets_debugger_session_error *error, const xxwidgets_debugger_session *session, xxwidgets_status status)
{
    const char *message = NULL;
    memset(error, 0, sizeof(*error));
    error->status = status;
    if (status == XXWIDGETS_OK) return;
    if (session) {
        if (session->ops->error_code) error->backend_code = session->ops->error_code(session->context);
        if (session->ops->error_message) message = session->ops->error_message(session->context);
    }
    if (!message || !*message) message = xxwidgets_status_string(status);
    snprintf(error->message, sizeof(error->message), "%s", message);
}

static void debugger_error(debugger_snapshot *snapshot, unsigned pane, const xxwidgets_debugger_session *session, xxwidgets_status status, size_t received,
                           size_t requested)
{
    xxwidgets_debugger_session_error error;
    /* An OK short read is a provider-independent availability error. Avoid
     * copying diagnostics left over from an unrelated provider operation. */
    if (status == XXWIDGETS_OK) {
        status = XXWIDGETS_UNAVAILABLE;
        session = NULL;
    }
    capture_error(&error, session, status);
    if (snapshot->first_error.status == XXWIDGETS_OK) snapshot->first_error = error;
    if (snapshot->pane_status[pane][0]) return;
    if (requested) snprintf(snapshot->pane_status[pane], sizeof(snapshot->pane_status[pane]), "%.110s (%zu/%zu)", error.message, received, requested);
    else snprintf(snapshot->pane_status[pane], sizeof(snapshot->pane_status[pane]), "%s", error.message);
}

static void mark_register_changes(xxwidgets_debugger *view, debugger_snapshot *snapshot, xxwidgets_debugger_change_mode changes)
{
    xxwidgets_widget *table = xxwidgets_debugger_control(view, XXWIDGETS_DEBUGGER_CONTROL_REGISTERS);
    size_t old_count = xxwidgets_debugger_registers_count(table), i, j;
    if (old_count > 4096u) old_count = 4096u;
    for (i = 0; i < snapshot->registers.count; ++i) {
        for (j = 0; j < old_count; ++j) {
            xxwidgets_debugger_register previous;
            if (xxwidgets_debugger_registers_get_row(table, j, &previous) != XXWIDGETS_OK) break;
            if (previous.name && !strcmp(previous.name, snapshot->registers.rows[i].name)) {
                if (!previous.value || strcmp(previous.value, snapshot->registers.rows[i].value) ||
                    (changes == XXWIDGETS_DEBUGGER_PRESERVE_CHANGES && (previous.flags & XXWIDGETS_DEBUGGER_CHANGED)))
                    snapshot->registers.rows[i].flags |= XXWIDGETS_DEBUGGER_CHANGED;
                break;
            }
        }
    }
}

static void read_instructions(debugger_snapshot *snapshot, const xxwidgets_debugger_session *session, uint64_t tid, uint64_t address, uint64_t pc, uint64_t end, size_t count,
                              const xxwidgets_debugger_session_breakpoint *breakpoints, size_t breakpoint_count)
{
    size_t i;
    for (i = 0; i < count; ++i) {
        uint32_t length = 0;
        size_t got = 0, j;
        unsigned char bytes[16];
        xxwidgets_status status;
        int provider_failure;
        xxwidgets_debugger_instruction *row = &snapshot->instructions[i];
        if (end && address >= end) break;
        status = session_decode_impl(session, tid, address, snapshot->instruction_text[i], DEBUGGER_INSTRUCTION_TEXT, &length, &provider_failure);
        if (status != XXWIDGETS_OK) {
            debugger_error(snapshot, XXWIDGETS_DEBUGGER_CONTROL_DISASM, provider_failure ? session : NULL, status, i, count);
            break;
        }
        /* IA-64 slots share a physical bundle. A logical IP delta is not a byte count. */
        int bundle = snapshot->profile && snapshot->profile->arch == XXWIDGETS_DEBUGGER_ARCH_IA64;
        size_t byte_count = bundle ? 16u : length;
        uint64_t start = bundle ? address & ~UINT64_C(15) : address;
        status = session_read_impl(session, start, bytes, byte_count, &got, &provider_failure);
        if (status != XXWIDGETS_OK || got != byte_count) debugger_error(snapshot, XXWIDGETS_DEBUGGER_CONTROL_DISASM, provider_failure ? session : NULL, status, got, byte_count);
        for (j = 0; j < byte_count; ++j) {
            char *at = snapshot->instruction_bytes[i] + j * 3u;
            if (j < got) snprintf(at, 4u, "%02X%s", (unsigned)bytes[j], j + 1u < byte_count ? " " : "");
            else snprintf(at, 4u, "??%s", j + 1u < byte_count ? " " : "");
        }
        row->address = address;
        row->bytes = snapshot->instruction_bytes[i];
        row->instruction = snapshot->instruction_text[i];
        row->comment = "";
        if (address == pc) row->flags |= XXWIDGETS_DEBUGGER_CURRENT;
        for (j = 0; j < breakpoint_count; ++j)
            if (breakpoints[j].enabled && breakpoints[j].address == address) row->flags |= XXWIDGETS_DEBUGGER_BREAKPOINT;
        ++snapshot->instruction_count;
        if ((uint64_t)length > UINT64_MAX - address) {
            if (i + 1u < count) debugger_error(snapshot, XXWIDGETS_DEBUGGER_CONTROL_DISASM, NULL, XXWIDGETS_UNAVAILABLE, i + 1u, count);
            break;
        }
        address += length;
    }
}

static void read_memory(debugger_snapshot *snapshot, const xxwidgets_debugger_session *session, uint64_t address, size_t size)
{
    xxwidgets_status status;
    int provider_failure;
    snapshot->memory_address = address;
    if (!range_valid(address, size)) {
        debugger_error(snapshot, XXWIDGETS_DEBUGGER_CONTROL_HEX, NULL, XXWIDGETS_INVALID_ARGUMENT, 0, size);
        return;
    }
    status = session_read_impl(session, address, snapshot->memory, size, &snapshot->memory_size, &provider_failure);
    if (status != XXWIDGETS_OK || snapshot->memory_size != size)
        debugger_error(snapshot, XXWIDGETS_DEBUGGER_CONTROL_HEX, provider_failure ? session : NULL, status, snapshot->memory_size, size);
}

static void read_stack(xxwidgets_widget *table, debugger_snapshot *snapshot, const xxwidgets_debugger_session *session, uint64_t address, const xxwidgets_debugger_target *target, size_t count,
                       xxwidgets_debugger_change_mode changes)
{
    size_t word_size = snapshot->profile->word_size;
    count = xxwidgets_debugger_stack_window(&target->cpu, address, count);
    uint64_t end = xxwidgets_debugger_session_range_end(session, address, 0);
    if (end && word_size && (end - address) / word_size < count) count = (size_t)((end - address) / word_size);
    if (!count) return; /* Empty stack at the end of local store. */
    size_t size = count * word_size, got = 0, i;
    xxwidgets_status status;
    int provider_failure;
    if (!range_valid(address, size)) {
        debugger_error(snapshot, XXWIDGETS_DEBUGGER_CONTROL_STACK, NULL, XXWIDGETS_INVALID_ARGUMENT, 0, size);
        return;
    }
    status = session_read_impl(session, address, snapshot->stack_bytes, size, &got, &provider_failure);
    if (status != XXWIDGETS_OK || got != size) debugger_error(snapshot, XXWIDGETS_DEBUGGER_CONTROL_STACK, provider_failure ? session : NULL, status, got, size);
    /* Only annotate a frame register that points at a complete displayed
     * word. Optimized code may use it as an ordinary general register. */
    uint64_t frame = 0;
    int show_frame = xxwidgets_debugger_frame_pointer(&target->cpu, &frame) && frame && frame >= address &&
                     got >= word_size && frame - address <= got - word_size && (frame - address) % word_size == 0;
    snapshot->origins.sp = target->sp;
    snapshot->origins.frame = show_frame ? frame : 0;
    snapshot->stack_count = got ? (got + word_size - 1u) / word_size : 1u;
    for (i = 0; i < snapshot->stack_count; ++i) {
        xxwidgets_debugger_stack_entry *row = &snapshot->stack[i];
        size_t offset = i * word_size, available = got > offset ? got - offset : 0;
        row->address = address + offset;
        row->value = snapshot->stack_values[i];
        row->comment = snapshot->stack_comments[i];
        if (row->address == target->sp) row->flags |= XXWIDGETS_DEBUGGER_CURRENT;
        if (available > word_size) available = word_size;
        (void)snapshot->profile->stack_word(snapshot->big_endian, snapshot->stack_bytes + offset, available, snapshot->stack_values[i]);
        if (available < word_size) snprintf(snapshot->stack_comments[i], sizeof(snapshot->stack_comments[i]), "%s", got ? "partial read" : "unreadable");
        else {
            char *label = snapshot->stack_comments[i];
            size_t capacity = sizeof(snapshot->stack_comments[i]);
            xxwidgets_stack_offset(label, capacity, "SP", row->address, target->sp);
            if (show_frame) {
                size_t used = strlen(label);
                label[used++] = ' ';
                xxwidgets_stack_offset(label + used, capacity - used, snapshot->profile->frame_alias,
                             row->address, frame);
            }
            xxwidgets_debugger_stack_entry first, old;
            if (changes != XXWIDGETS_DEBUGGER_RESET_CHANGES && xxwidgets_debugger_stack_count(table) &&
                xxwidgets_debugger_stack_get_row(table, 0, &first) == XXWIDGETS_OK && row->address >= first.address) {
                uint64_t index = (row->address - first.address) / word_size;
                if (index < xxwidgets_debugger_stack_count(table) &&
                    xxwidgets_debugger_stack_get_row(table, (size_t)index, &old) == XXWIDGETS_OK &&
                    old.address == row->address && old.value &&
                    (strcmp(old.value, row->value) ||
                     (changes == XXWIDGETS_DEBUGGER_PRESERVE_CHANGES && (old.flags & XXWIDGETS_DEBUGGER_CHANGED))))
                    row->flags |= XXWIDGETS_DEBUGGER_CHANGED;
            }
        }
    }
}

static xxwidgets_status apply_snapshot(xxwidgets_debugger *view, const debugger_snapshot *snapshot)
{
    xxwidgets_status status = XXWIDGETS_OK;
    unsigned pane;
    for (pane = 0; pane < 4u && status == XXWIDGETS_OK; ++pane) {
        if (!snapshot->enabled[pane]) continue;
        switch (pane) {
            case XXWIDGETS_DEBUGGER_CONTROL_DISASM:
                status = xxwidgets_debugger_set_profile_rows(xxwidgets_debugger_control(view, XXWIDGETS_DEBUGGER_CONTROL_DISASM),
                    XXWIDGETS_DEBUGGER_DISASM, snapshot->instructions, snapshot->instruction_count, NULL, snapshot->profile, snapshot->big_endian, NULL);
                break;
            case XXWIDGETS_DEBUGGER_CONTROL_REGISTERS:
                status = xxwidgets_debugger_set_profile_rows(xxwidgets_debugger_control(view, XXWIDGETS_DEBUGGER_CONTROL_REGISTERS),
                    XXWIDGETS_DEBUGGER_REGISTERS, snapshot->registers.rows, snapshot->registers.count, snapshot->register_comments,
                    snapshot->profile, snapshot->big_endian, NULL);
                break;
            case XXWIDGETS_DEBUGGER_CONTROL_HEX: status = xxwidgets_debugger_set_memory(view, snapshot->memory_address, snapshot->memory, snapshot->memory_size); break;
            default:
                status = xxwidgets_debugger_set_profile_rows(xxwidgets_debugger_control(view, XXWIDGETS_DEBUGGER_CONTROL_STACK),
                    XXWIDGETS_DEBUGGER_STACK, snapshot->stack, snapshot->stack_count, NULL, snapshot->profile, snapshot->big_endian, &snapshot->origins);
                break;
        }
        if (status == XXWIDGETS_OK) status = xxwidgets_debugger_set_pane_status(view, (xxwidgets_debugger_control_id)pane, snapshot->pane_status[pane]);
    }
    return status;
}

/* A hidden pane may still hold rows from the preceding CPU or byte order. */
static xxwidgets_debugger_change_mode pane_changes(xxwidgets_widget *table, const debugger_snapshot *snapshot, xxwidgets_debugger_change_mode changes)
{
    int order;
    const xxwidgets_debugger_view_profile *previous = xxwidgets_debugger_table_profile(table, &order);
    return previous == snapshot->profile && order == snapshot->big_endian ? changes : XXWIDGETS_DEBUGGER_RESET_CHANGES;
}

static xxwidgets_status refresh_panes(unsigned mask, xxwidgets_debugger_change_mode changes, xxwidgets_debugger *view, const xxwidgets_debugger_session *session, uint64_t tid,
                                                    const xxwidgets_debugger_refresh_options *options, xxwidgets_debugger_session_error *error)
{
    xxwidgets_debugger_refresh_options defaults = {0};
    static const xxwidgets_kind compatible_kinds[] = {XXWIDGETS_DEBUGGER_DISASM, XXWIDGETS_DEBUGGER_REGISTERS, XXWIDGETS_HEXVIEW, XXWIDGETS_DEBUGGER_STACK};
    xxwidgets_debugger_session_state state;
    xxwidgets_debugger_target target = {0};
    xxwidgets_debugger_session_breakpoint *breakpoints = NULL;
    debugger_snapshot *snapshot;
    xxwidgets_status status, display_status;
    uint64_t disassembly_address, memory_address, stack_address;
    size_t instruction_count, memory_size, stack_count, breakpoint_count = 0, breakpoint_capacity = 0;
    unsigned pane;
    int enabled[4] = {0}, any_enabled = 0, need_target, provider_failure;
    if (error) memset(error, 0, sizeof(*error));
    if (!view || !session_valid(session)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!options) options = &defaults;
    instruction_count = options->instruction_count ? options->instruction_count : 32u;
    memory_size = options->memory_size ? options->memory_size : 256u;
    stack_count = options->stack_count ? options->stack_count : 32u;
    if (instruction_count > XXWIDGETS_DEBUGGER_MAX_INSTRUCTIONS || memory_size > XXWIDGETS_DEBUGGER_MAX_MEMORY || stack_count > XXWIDGETS_DEBUGGER_MAX_STACK)
        return XXWIDGETS_INVALID_ARGUMENT;
    status = session_state_impl(session, &state, &provider_failure);
    if (status != XXWIDGETS_OK) {
        if (error) capture_error(error, provider_failure ? session : NULL, status);
        return status;
    }
    if (state != XXWIDGETS_DEBUGGER_SESSION_STOPPED && state != XXWIDGETS_DEBUGGER_SESSION_HALTED) {
        if (error) capture_error(error, NULL, XXWIDGETS_BUSY);
        return XXWIDGETS_BUSY;
    }
    for (pane = 0; pane < 4u; ++pane) {
        xxwidgets_widget *control;
        int visible;
        status = xxwidgets_debugger_get_panel_visible(view, (xxwidgets_debugger_control_id)pane, &visible);
        if (status != XXWIDGETS_OK) return status;
        control = xxwidgets_debugger_control(view, (xxwidgets_debugger_control_id)pane);
        enabled[pane] = (mask & (1u << pane)) && visible && control && xxwidgets_widget_kind(control) == compatible_kinds[pane];
        any_enabled |= enabled[pane];
    }
    if (!any_enabled) return XXWIDGETS_OK;
    need_target = enabled[XXWIDGETS_DEBUGGER_CONTROL_DISASM] || enabled[XXWIDGETS_DEBUGGER_CONTROL_REGISTERS] || enabled[XXWIDGETS_DEBUGGER_CONTROL_STACK] ||
                  (enabled[XXWIDGETS_DEBUGGER_CONTROL_HEX] && !options->has_memory_address);
    if (need_target) {
        status = session_target_impl(session, tid, &target, &provider_failure);
        if (status != XXWIDGETS_OK) {
            if (error) capture_error(error, provider_failure ? session : NULL, status);
            return status;
        }
    }
    snapshot = (debugger_snapshot *)calloc(1, sizeof(*snapshot));
    if (!snapshot) return XXWIDGETS_OUT_OF_MEMORY;
    memcpy(snapshot->enabled, enabled, sizeof(enabled));
    snapshot->profile = xxwidgets_debugger_view_for_cpu(&target.cpu);
    snapshot->big_endian = target.big_endian;
    disassembly_address = options->has_disassembly_address ? options->disassembly_address : target.pc;
    memory_address = options->has_memory_address ? options->memory_address : target.pc;
    stack_address = options->has_stack_address ? options->stack_address : target.sp;
    if (enabled[XXWIDGETS_DEBUGGER_CONTROL_REGISTERS]) {
        status = xxwidgets_debugger_format_registers(&target.cpu, &snapshot->registers);
        if (status != XXWIDGETS_OK) {
            free(snapshot);
            return status;
        }
        xxwidgets_widget *table = xxwidgets_debugger_control(view, XXWIDGETS_DEBUGGER_CONTROL_REGISTERS);
        if (pane_changes(table, snapshot, changes) != XXWIDGETS_DEBUGGER_RESET_CHANGES) mark_register_changes(view, snapshot, changes);
    }
    if (enabled[XXWIDGETS_DEBUGGER_CONTROL_DISASM] && session->ops->list_breakpoints) {
        const xxwidgets_debugger_session *diagnostic_session = session;
        status = xxwidgets_debugger_session_list_breakpoints(session, NULL, 0, &breakpoint_count);
        if ((status == XXWIDGETS_OK || status == XXWIDGETS_BUFFER_TOO_SMALL) && breakpoint_count) {
            breakpoint_capacity = breakpoint_count < DEBUGGER_BREAKPOINT_LIMIT ? breakpoint_count : DEBUGGER_BREAKPOINT_LIMIT;
            breakpoints = (xxwidgets_debugger_session_breakpoint *)calloc(breakpoint_capacity, sizeof(*breakpoints));
            if (!breakpoints) {
                free(snapshot);
                return XXWIDGETS_OUT_OF_MEMORY;
            }
            status = xxwidgets_debugger_session_list_breakpoints(session, breakpoints, breakpoint_capacity, &breakpoint_count);
            if (breakpoint_count > breakpoint_capacity) {
                breakpoint_count = breakpoint_capacity;
                if (status == XXWIDGETS_OK) {
                    status = XXWIDGETS_BUFFER_TOO_SMALL;
                    diagnostic_session = NULL;
                }
            }
        }
        if (status != XXWIDGETS_OK) {
            debugger_error(snapshot, XXWIDGETS_DEBUGGER_CONTROL_DISASM, diagnostic_session, status, 0, 0);
            if (status != XXWIDGETS_BUFFER_TOO_SMALL) breakpoint_count = 0;
        }
    }
    /* A method or image can end before the last requested row. */
    uint64_t code_end = enabled[XXWIDGETS_DEBUGGER_CONTROL_DISASM] ?
        xxwidgets_debugger_session_range_end(session, disassembly_address, 1) : 0;
    uint64_t memory_end = enabled[XXWIDGETS_DEBUGGER_CONTROL_HEX] ?
        xxwidgets_debugger_session_range_end(session, memory_address, 0) : 0;
    if (memory_end && memory_end - memory_address < memory_size) memory_size = (size_t)(memory_end - memory_address);
    if (enabled[XXWIDGETS_DEBUGGER_CONTROL_DISASM])
        read_instructions(snapshot, session, tid, disassembly_address, target.pc, code_end, instruction_count, breakpoints, breakpoint_count);
    if (enabled[XXWIDGETS_DEBUGGER_CONTROL_HEX]) read_memory(snapshot, session, memory_address, memory_size);
    if (enabled[XXWIDGETS_DEBUGGER_CONTROL_STACK]) {
        xxwidgets_widget *table = xxwidgets_debugger_control(view, XXWIDGETS_DEBUGGER_CONTROL_STACK);
        read_stack(table, snapshot, session, stack_address, &target, stack_count, pane_changes(table, snapshot, changes));
    }
    free(breakpoints);
    if (options->row_comment) {
        for (size_t i = 0; i < snapshot->instruction_count; ++i) {
            const char *text = options->row_comment(options->comment_context, XXWIDGETS_DEBUGGER_CONTROL_DISASM, i);
            if (text && *text) snapshot->instructions[i].comment = text;
        }
        for (size_t i = 0; i < snapshot->registers.count; ++i)
            snapshot->register_comments[i] = options->row_comment(options->comment_context, XXWIDGETS_DEBUGGER_CONTROL_REGISTERS, i);
        for (size_t i = 0; i < snapshot->stack_count; ++i) {
            const char *text = options->row_comment(options->comment_context, XXWIDGETS_DEBUGGER_CONTROL_STACK, i);
            char *label = snapshot->stack_comments[i];
            size_t used = strlen(label);
            if (!text || !*text) continue;
            if (!used) {
                snapshot->stack[i].comment = text;
                continue;
            }
            /* Long exported names must survive the stack offset prefix.
             * Allocate only for rows that exceed the inline buffer. */
            size_t length = strlen(text);
            if (length > SIZE_MAX - used - 3) continue;
            if (used + length + 3 > sizeof(snapshot->stack_comments[i])) {
                char *combined = malloc(used + length + 3);
                if (!combined) continue;
                memcpy(combined, label, used);
                snapshot->extended_comments[i] = combined;
                snapshot->stack[i].comment = label = combined;
            }
            memcpy(label + used, "  ", 2);
            memcpy(label + used + 2, text, length + 1);
        }
    }
    for (size_t i = 0; i < snapshot->registers.count; ++i) {
        if (snapshot->register_comments[i] && *snapshot->register_comments[i]) continue;
        unsigned parameter;
        if (xxwidgets_debugger_dalvik_parameter(&target.cpu, snapshot->registers.rows[i].name, &parameter)) {
            snprintf(snapshot->register_details[i], sizeof(snapshot->register_details[i]), "P%u / incoming word", parameter);
            snapshot->register_comments[i] = snapshot->register_details[i];
            continue;
        }
        if (xxwidgets_debugger_retro_detail(snapshot->profile->arch, &snapshot->registers.rows[i], snapshot->register_details[i]))
            snapshot->register_comments[i] = snapshot->register_details[i];
    }
    if (error) *error = snapshot->first_error;
    display_status = apply_snapshot(view, snapshot);
    if (display_status == XXWIDGETS_OK) display_status = snapshot->first_error.status;
    for (size_t i = 0; i < snapshot->stack_count; ++i) free(snapshot->extended_comments[i]);
    free(snapshot);
    return display_status;
}

xxwidgets_status xxwidgets_debugger_refresh_session_ex(xxwidgets_debugger *view, const xxwidgets_debugger_session *session, uint64_t tid,
                                                       const xxwidgets_debugger_refresh_options *options, xxwidgets_debugger_change_mode changes,
                                                       xxwidgets_debugger_session_error *error)
{
    if ((unsigned)changes > XXWIDGETS_DEBUGGER_PRESERVE_CHANGES) return XXWIDGETS_INVALID_ARGUMENT;
    return refresh_panes(15u, changes, view, session, tid, options, error);
}

xxwidgets_status xxwidgets_debugger_refresh_session(xxwidgets_debugger *view, const xxwidgets_debugger_session *session, uint64_t tid,
                                                    const xxwidgets_debugger_refresh_options *options, xxwidgets_debugger_session_error *error)
{
    return refresh_panes(15u, XXWIDGETS_DEBUGGER_COMPARE_CHANGES, view, session, tid, options, error);
}

xxwidgets_status xxwidgets_debugger_refresh_pane_ex(xxwidgets_debugger *view, xxwidgets_debugger_control_id pane, const xxwidgets_debugger_session *session,
                                                    uint64_t tid, const xxwidgets_debugger_refresh_options *options, xxwidgets_debugger_change_mode changes,
                                                    xxwidgets_debugger_session_error *error)
{
    if ((unsigned)pane > XXWIDGETS_DEBUGGER_CONTROL_STACK || (unsigned)changes > XXWIDGETS_DEBUGGER_PRESERVE_CHANGES)
        return XXWIDGETS_INVALID_ARGUMENT;
    return refresh_panes(1u << pane, changes, view, session, tid, options, error);
}

xxwidgets_status xxwidgets_debugger_refresh_pane(xxwidgets_debugger *view, xxwidgets_debugger_control_id pane, const xxwidgets_debugger_session *session,
                                                 uint64_t tid, const xxwidgets_debugger_refresh_options *options, xxwidgets_debugger_session_error *error)
{
    return xxwidgets_debugger_refresh_pane_ex(view, pane, session, tid, options, XXWIDGETS_DEBUGGER_COMPARE_CHANGES, error);
}
