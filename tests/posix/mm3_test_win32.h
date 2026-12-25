/* What the contract tests take from MSVC's C library and Win32 beyond the
 * port's own POSIX layer (src/compat/posix/windows.h). Forced in after that
 * header by tests/cc.py, off Windows only; the game never sees it. */
#pragma once
#include <windows.h>
#include <errno.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef __mm3_declspec_noinline
#define __mm3_declspec_noinline __attribute__((noinline))
#define __mm3_declspec_dllexport __attribute__((visibility("default")))
#endif

/* An assert that fails already ends the process without a dialog here. */
#define _WRITE_ABORT_MSG 1u
#define _CALL_REPORTFAULT 2u
#define _set_abort_behavior(flags, mask) ((void)0)

typedef uint64_t *PULONG64;

#define _mkdir(path) mkdir((path), 0777)

static inline int _dupenv_s(char **value, size_t *length, const char *name)
{
    const char *found = getenv(name);
    *value = found ? strdup(found) : NULL;
    if (length) *length = *value ? strlen(*value) + 1 : 0;
    return found && !*value ? ENOMEM : 0;
}

static inline int fopen_s(FILE **file, const char *path, const char *mode)
{
    *file = fopen(path, mode);
    return *file ? 0 : errno;
}

#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
static inline DWORD GetFileAttributesA(const char *path)
{
    struct stat info;
    if (stat(path, &info)) return INVALID_FILE_ATTRIBUTES;
    return S_ISDIR(info.st_mode) ? 0x10u : 0x80u;
}
#endif
#define DeleteFileA(path) (!unlink(path))
