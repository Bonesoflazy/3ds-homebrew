// Small helpers for commented text files (shared by the apps: add ../../shared to SOURCES and INCLUDES).
// Lines may end in CRLF and files may start with a UTF-8 BOM (files edited on Windows); both are skipped.
#pragma once
#include <3ds.h>
#include <stdbool.h>

char* text_read(const char* path);        // whole file, NUL-terminated (free() it); NULL if missing
char* text_body(char* buf);               // skips a UTF-8 BOM
char* text_next_line(char** cursor);      // cuts the next line (trailing spaces and \r removed); NULL at the end
char* text_skip_ws(char* s);
void  text_trim_end(char* s);
void  text_strip_comment(char* s);        // a '#' at the start or after a space starts a comment
bool  text_float(const char* s, float* out);
bool  text_hex(const char* s, u32* out);  // RRGGBB
bool  text_two_floats(char* val, float* a, float* b);
// Reads a commented "key = value" file, calling fn for each setting. False if the file is missing.
bool  text_settings(const char* path, void (*fn)(const char* key, char* val));
