#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ERROR_LOG_SIZE 5
#define ERROR_LOG_TEXT 192

typedef struct {
    uint32_t epoch;
    char when[24];
    char source[12];
    char text[ERROR_LOG_TEXT];
} error_log_entry_t;

void error_log_init(void);
void error_clock_start(void);
bool error_clock_synced(void);
void error_clock_now(char *out, size_t cap);

void error_format_jk(uint32_t mask, char *out, size_t cap);
void error_format_growatt(uint16_t fault, uint16_t warn_low, uint16_t warn_high, char *out, size_t cap);

void error_log_note_growatt(uint16_t fault, uint16_t warn_low, uint16_t warn_high);
void error_log_note_jk(uint32_t mask);

/* Newest first. Returns the number of entries copied. */
int error_log_copy(error_log_entry_t *out, int max);
