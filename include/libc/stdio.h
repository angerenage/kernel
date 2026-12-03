#pragma once

#include <stdarg.h>
#include <stddef.h>

#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

typedef struct libc_file FILE;

#ifdef RUNTIME_STDIO_TEST
#define stdin runtime_stdin
#define stdout runtime_stdout
#define stderr runtime_stderr
#define fopen runtime_fopen
#define fclose runtime_fclose
#define fread runtime_fread
#define fwrite runtime_fwrite
#define fseek runtime_fseek
#define ftell runtime_ftell
#define feof runtime_feof
#define ferror runtime_ferror
#define clearerr runtime_clearerr
#define fflush runtime_fflush
#endif

extern FILE* stdin;
extern FILE* stdout;
extern FILE* stderr;

FILE* fopen(const char* restrict path, const char* restrict mode);
int fclose(FILE* stream);

size_t fread(void* restrict buffer, size_t size, size_t count, FILE* restrict stream);
size_t fwrite(const void* restrict buffer, size_t size, size_t count, FILE* restrict stream);
int fseek(FILE* stream, long offset, int origin);
long ftell(FILE* stream);

int feof(FILE* stream);
int ferror(FILE* stream);
void clearerr(FILE* stream);
int fflush(FILE* stream);

int putchar(int);
int puts(const char*);
int printf(const char* restrict format, ...);
int fprintf(FILE* restrict stream, const char* restrict format, ...);
int vfprintf(FILE* restrict stream, const char* restrict format, va_list arguments);
int sprintf(char* restrict buffer, const char* restrict format, ...);
int snprintf(char* restrict buffer, size_t size, const char* restrict format, ...);
int vsnprintf(char* restrict buffer, size_t size, const char* restrict format, va_list arguments);
int fputs(const char* restrict string, FILE* restrict stream);
int putc(int character, FILE* stream);
