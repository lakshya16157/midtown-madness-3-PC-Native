#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "kernel.h"
#include "string_ci.h"
#include "mm3_seville_shadow.h"

#ifndef _WIN32
#include <unistd.h>
#endif

/* The taxi paint (Seville.2) is missing the second mesh in its bodyShape
 * node. The Flame paint (Seville.1) and the taxi's own distant model have
 * identical stencil geometry, including the same bounds and indices.
 * Restore that one mesh from the installed Flame model, changing its two
 * embedded names to Seville.2. The source models are opened read-only.
 *
 * Offsets below are for the verified retail CMP v115 models, including the
 * version with the repository's reflection normalization. Exact size and
 * fingerprint checks prevent splicing into an unfamiliar or modded model. */
#define TAXI_SIZE 344457u
#define TAXI_SLOT 319597u
#define FLAME_SIZE 370667u
#define FLAME_SLOT 320269u
#define SHADOW_SIZE 25539u
#define FIXED_SIZE (TAXI_SIZE + SHADOW_SIZE - 1u)
#define RETAIL_TAXI UINT64_C(0xf2c27dea34e5df85)
#define NORMALIZED_TAXI UINT64_C(0x17ab1c98a79e2f60)
#define FLAME_SHADOW UINT64_C(0x351a4c544a262249)

static const char taxi_path[] = "D:\\Data\\Shared\\Cars\\Seville.2\\body.cmp";
static const char flame_path[] = "D:\\Data\\Shared\\Cars\\Seville.1\\body.cmp";
static const char cache_taxi_path[] = "Z:\\Data\\Shared\\Cars\\Seville.2\\body.cmp";
/* Distinct cache names prevent two running installations with different
 * source bytes from replacing one another's derived model. */
static const char retail_cache[] = "\\Device\\Harddisk0\\Partition5\\mm3_seville2_shadow_retail_v1.cmp";
static const char normalized_cache[] = "\\Device\\Harddisk0\\Partition5\\mm3_seville2_shadow_normalized_v1.cmp";
static const char *corrected_path;
static xbox_host_char cached_taxi[MAX_PATH];

static uint64_t fingerprint(const unsigned char *data, size_t length)
{
    uint64_t hash = UINT64_C(0xcbf29ce484222325);
    for (size_t i = 0; i < length; ++i)
        hash = (hash ^ data[i]) * UINT64_C(0x100000001b3);
    return hash;
}

static int read_exact(const xbox_host_char *path, unsigned char *data, size_t length)
{
#ifdef _WIN32
    FILE *file = _wfopen(path, L"rb");
#else
    FILE *file = fopen(path, "rb");
#endif
    int success;
    if (!file) return 0;
    success = fread(data, 1, length, file) == length &&
              fgetc(file) == EOF && !ferror(file);
    if (fclose(file)) success = 0;
    return success;
}

static int write_atomic(const xbox_host_char *path, const unsigned char *data, size_t length)
{
    xbox_host_char temporary[MAX_PATH + 64];
#ifdef _WIN32
    HANDLE file = INVALID_HANDLE_VALUE;
    DWORD written = 0;
    int success;
    for (unsigned attempt = 0; attempt < 16; ++attempt) {
        if (swprintf(temporary, MAX_PATH + 64, L"%ls.%lu.%u.tmp", path,
                     GetCurrentProcessId(), attempt) < 0) return 0;
        file = CreateFileW(temporary, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_EXISTS) break;
    }
    if (file == INVALID_HANDLE_VALUE) return 0;
    success = WriteFile(file, data, (DWORD)length, &written, NULL) &&
              written == length && FlushFileBuffers(file);
    if (!CloseHandle(file)) success = 0;
    if (success && MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return 1;
    DeleteFileW(temporary);
#else
    int fd, success;
    FILE *file;
    if (snprintf(temporary, sizeof temporary, "%s.XXXXXX", path) >= (int)sizeof temporary)
        return 0;
    fd = mkstemp(temporary);
    if (fd < 0) return 0;
    file = fdopen(fd, "wb");
    if (!file) {
        close(fd);
        unlink(temporary);
        return 0;
    }
    success = fwrite(data, 1, length, file) == length && !fflush(file) && !fsync(fd);
    if (fclose(file)) success = 0;
    if (success && !rename(temporary, path)) return 1;
    unlink(temporary);
#endif
    return 0;
}

/* The game probes Z: before D:. A loose cache copy of the verified retail
 * model must not mask the fix; custom cached geometry is left available. */
static int cached_taxi_is_original(void)
{
    unsigned char *data;
    uint64_t hash = 0;
    if (!cached_taxi[0]) return 0;
    data = malloc(TAXI_SIZE);
    if (!data) return 0;
    if (read_exact(cached_taxi, data, TAXI_SIZE))
        hash = fingerprint(data, TAXI_SIZE);
    free(data);
    return hash == RETAIL_TAXI || hash == NORMALIZED_TAXI;
}

/* This callback runs on guest worker threads. Only the taxi's model paths are
 * redirected, and corrected_path is initialized before guest execution. */
static const char *rewrite_taxi_path(const char *path)
{
    char normalized[MAX_PATH];
    if (strchr(path, '/')) {
        size_t length = strlen(path);
        if (length >= sizeof normalized) return NULL;
        for (size_t i = 0; i <= length; ++i)
            normalized[i] = path[i] == '/' ? '\\' : path[i];
        path = normalized;
    }
    if (recomp_strings_equal_ci(path, taxi_path) ||
        recomp_strings_equal_ci(path, "\\??\\D:\\Data\\Shared\\Cars\\Seville.2\\body.cmp") ||
        recomp_strings_equal_ci(path, "\\Device\\CdRom0\\Data\\Shared\\Cars\\Seville.2\\body.cmp") ||
        ((recomp_strings_equal_ci(path, cache_taxi_path) ||
          recomp_strings_equal_ci(path, "\\??\\Z:\\Data\\Shared\\Cars\\Seville.2\\body.cmp") ||
          recomp_strings_equal_ci(path, "\\Device\\Harddisk0\\Partition3\\Data\\Shared\\Cars\\Seville.2\\body.cmp") ||
          recomp_strings_equal_ci(path, "\\Device\\Harddisk0\\Partition4\\Data\\Shared\\Cars\\Seville.2\\body.cmp") ||
          recomp_strings_equal_ci(path, "\\Device\\Harddisk0\\Partition5\\Data\\Shared\\Cars\\Seville.2\\body.cmp")) &&
         cached_taxi_is_original())) {
        fprintf(stderr, "[MM3_ASSET_FIX] loading corrected Seville taxi model: %s\n", path);
        return corrected_path;
    }
    return NULL;
}

void mm3_seville_shadow_init(void)
{
    xbox_host_char taxi[MAX_PATH], flame[MAX_PATH], cache[MAX_PATH];
    unsigned char *model = malloc(FIXED_SIZE), *donor = malloc(FLAME_SIZE);
    const char *replacement;
    uint64_t original_hash;
    if (!model || !donor ||
        !xbox_translate_path(taxi_path, taxi, MAX_PATH) ||
        !xbox_translate_path(flame_path, flame, MAX_PATH) ||
        !read_exact(taxi, model, TAXI_SIZE)) goto done;

    original_hash = fingerprint(model, TAXI_SIZE);
    if (original_hash == RETAIL_TAXI) replacement = retail_cache;
    else if (original_hash == NORMALIZED_TAXI) replacement = normalized_cache;
    else goto done; /* Already repaired or a different model. */

    if (!read_exact(flame, donor, FLAME_SIZE) ||
        fingerprint(donor + FLAME_SLOT, SHADOW_SIZE) != FLAME_SHADOW ||
        !xbox_translate_path(replacement, cache, MAX_PATH)) goto done;

    /* Replace the one-byte missing-mesh terminator with the complete donor
     * mesh slot. The CMP format has no file-wide length or offset table. */
    memmove(model + TAXI_SLOT + SHADOW_SIZE, model + TAXI_SLOT + 1,
            TAXI_SIZE - TAXI_SLOT - 1);
    memcpy(model + TAXI_SLOT, donor + FLAME_SLOT, SHADOW_SIZE);
    model[TAXI_SLOT + 30] = '2';  /* Slot name, "seville.1" -> "seville.2". */
    model[TAXI_SLOT + 149] = '2'; /* The name in the mesh payload. */

    if ((!read_exact(cache, donor, FIXED_SIZE) || memcmp(model, donor, FIXED_SIZE)) &&
        !write_atomic(cache, model, FIXED_SIZE)) {
        /* On a concurrent first launch another process might have published
         * the identical cache while our atomic replace was blocked. */
        if (!read_exact(cache, donor, FIXED_SIZE) || memcmp(model, donor, FIXED_SIZE)) goto done;
    }
    if (!xbox_translate_path(cache_taxi_path, cached_taxi, MAX_PATH)) cached_taxi[0] = 0;
    corrected_path = replacement;
    g_xbox_path_rewrite = rewrite_taxi_path;
    fprintf(stderr, "[MM3_ASSET_FIX] restored Seville taxi body shadow\n");

done:
    free(donor);
    free(model);
}
