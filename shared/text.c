// Small helpers for commented text files (see text.h). Shared by the apps in apps/.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "text.h"

char* text_read(const char* path)
{
	FILE* f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char* buf = malloc(n + 1);
	if (buf && fread(buf, 1, n, f) != (size_t)n) { free(buf); buf = NULL; }
	if (buf) buf[n] = '\0';
	fclose(f);
	return buf;
}

char* text_body(char* buf)
{
	if ((u8)buf[0] == 0xEF && (u8)buf[1] == 0xBB && (u8)buf[2] == 0xBF) return buf + 3;   // UTF-8 BOM from Windows editors
	return buf;
}

char* text_next_line(char** cursor)
{
	char* s = *cursor;
	if (!*s) return NULL;
	char* nl = strchr(s, '\n');
	if (nl) { *nl = '\0'; *cursor = nl + 1; } else *cursor = s + strlen(s);
	text_trim_end(s);
	return s;
}

char* text_skip_ws(char* s) { while (*s == ' ' || *s == '\t') s++; return s; }

void text_trim_end(char* s)
{
	size_t n = strlen(s);
	while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) s[--n] = '\0';
}

void text_strip_comment(char* s)
{
	for (char* p = s; *p; p++) {
		if (*p == '#' && (p == s || p[-1] == ' ' || p[-1] == '\t')) { *p = '\0'; break; }
	}
	text_trim_end(s);
}

bool text_float(const char* s, float* out)
{
	char* end;
	float v = strtof(s, &end);
	if (end == s || *end) return false;
	*out = v;
	return true;
}

bool text_hex(const char* s, u32* out)
{
	if (strlen(s) != 6) return false;
	for (int i = 0; i < 6; i++) if (!isxdigit((unsigned char)s[i])) return false;
	*out = (u32)strtoul(s, NULL, 16);
	return true;
}

bool text_two_floats(char* val, float* a, float* b)
{
	char* sp = strpbrk(val, " \t");
	if (!sp) return false;
	*sp = '\0';
	return text_float(val, a) && text_float(text_skip_ws(sp + 1), b);
}

bool text_settings(const char* path, void (*fn)(const char* key, char* val))
{
	char* buf = text_read(path);
	if (!buf) return false;
	char* cur = text_body(buf);
	char* line;
	while ((line = text_next_line(&cur))) {
		char* t = text_skip_ws(line);
		text_strip_comment(t);
		char* eq = strchr(t, '=');
		if (!*t || !eq) continue;
		*eq = '\0';
		text_trim_end(t);
		fn(t, text_skip_ws(eq + 1));
	}
	free(buf);
	return true;
}
