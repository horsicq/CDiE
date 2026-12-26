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

/* cdie_app.c - see cdie_app.h. */

#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE /* _SC_PHYS_PAGES */
#endif

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "cdie_app.h"

#include <xxfclib/fs/xx_fs.h>
#include <xxfclib/global/xx_global.h>
#include <xxfclib/rt/xx_rt.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <stdlib.h>
#endif
#endif

/* 0 where the system does not say. */
static uint64_t cdie_physical_memory(void)
{
#if defined(_WIN32)
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) ? (uint64_t)status.ullTotalPhys : 0;
#elif defined(_SC_PHYS_PAGES) && defined(_SC_PAGESIZE)
    long nPages = sysconf(_SC_PHYS_PAGES);
    long nPageSize = sysconf(_SC_PAGESIZE);
    return nPages > 0 && nPageSize > 0 ? (uint64_t)nPages * (uint64_t)nPageSize : 0;
#else
    return 0;
#endif
}

void cdie_raise_file_memory_limit(void)
{
    const uint64_t nMaximum = (uint64_t)1024 * 1024 * 1024;
    uint64_t nLimit = cdie_physical_memory() / 8;

    if (sizeof(void *) <= 4) return;
    if (nLimit > nMaximum) nLimit = nMaximum;
    if (nLimit > xx_get_file_memory_limit()) xx_set_file_memory_limit(nLimit);
}

int cdie_path_exists(const char *pPath)
{
    return xx_fs_exists(pPath) ? 1 : 0;
}

/* xxfclib publishes xx_str_dup, but it allocates from the xx_mem_* pool while
 * everything else cdie touches comes from xx_rt_malloc. Twelve lines to keep
 * one free function across the whole program. */
char *cdie_strdup(const char *pText)
{
    size_t nLength;
    char *pResult;

    if (!pText) {
        return NULL;
    }
    nLength = xx_rt_strlen(pText);
    pResult = (char *)xx_rt_malloc(nLength + 1U);
    if (!pResult) {
        return NULL;
    }
    xx_rt_memcpy(pResult, pText, nLength);
    pResult[nLength] = '\0';
    return pResult;
}

/* xx_fs_path_dir would do this, but it returns an xx_mem_alloc block and the
 * caller frees with xx_rt_free. Same five lines, right allocator. */
static char *cdie_dir_of(const char *pPath)
{
    const char *pLast = NULL;
    const char *p = pPath;
    char *pResult;
    size_t nLength;

    for (; *p; p++) {
        if ((*p == '/') || (*p == '\\')) {
            pLast = p;
        }
    }
    if (!pLast) {
        return cdie_strdup("");
    }
    nLength = (size_t)(pLast - pPath);
    /* Keep the separator for filesystem and Windows drive roots. */
    if (!nLength || pPath[nLength - 1] == ':') ++nLength;
    pResult = (char *)xx_rt_malloc(nLength + 1U);
    if (!pResult) {
        return NULL;
    }
    xx_rt_memcpy(pResult, pPath, nLength);
    pResult[nLength] = '\0';
    return pResult;
}

char *cdie_app_dir(void)
{
#if defined(_WIN32)
    DWORD capacity = 512;
    /* Settings and databases use UTF-8 paths, including installations outside
     * the active Windows code page and paths longer than MAX_PATH. */
    while (capacity <= 32768) {
        WCHAR *wide = xx_rt_malloc((size_t)capacity * sizeof(*wide));
        DWORD length;
        char *utf8, *result;
        if (!wide) return NULL;
        length = GetModuleFileNameW(NULL, wide, capacity);
        if (!length) {
            xx_rt_free(wide);
            return NULL;
        }
        if (length < capacity) {
            wide[length] = 0;
            utf8 = xx_rt_utf16_to_utf8(wide);
            xx_rt_free(wide);
            if (!utf8) return NULL;
            result = cdie_dir_of(utf8);
            xx_rt_free(utf8);
            return result;
        }
        xx_rt_free(wide);
        capacity *= 2;
    }
    return NULL;
#elif defined(__APPLE__)
    char sPath[4096];
    uint32_t nPathSize = (uint32_t)sizeof(sPath);
    char *pLongPath = NULL;
    const char *pPath = sPath;
    char *pResolvedPath;
    char *pResult;

    if (_NSGetExecutablePath(sPath, &nPathSize) != 0) {
        /* The required size includes the terminator. Retry with that size
         * rather than losing the adjacent database on a long install path. */
        pLongPath = (char *)xx_rt_malloc(nPathSize);
        if (!pLongPath) {
            return cdie_strdup(".");
        }
        if (_NSGetExecutablePath(pLongPath, &nPathSize) != 0) {
            xx_rt_free(pLongPath);
            return cdie_strdup(".");
        }
        pPath = pLongPath;
    }

    /* The dyld path can contain symlinks or relative components. Resolve it
     * so the database is found beside the actual executable. */
    pResolvedPath = realpath(pPath, NULL);
    pResult = cdie_dir_of(pResolvedPath ? pResolvedPath : pPath);
    free(pResolvedPath);
    xx_rt_free(pLongPath);
    return pResult;
#else
    char sPath[4096];
    ssize_t nLen = readlink("/proc/self/exe", sPath, sizeof(sPath) - 1);

    if (nLen <= 0) {
        return cdie_strdup(".");
    }

    sPath[nLen] = 0;

    return cdie_dir_of(sPath);
#endif
}

char *cdie_path_native(const char *pPath)
{
    char *pResult = cdie_strdup(pPath);

#if defined(_WIN32)
    char *p = pResult;

    for (; p && *p; p++) {
        if (*p == '/') {
            *p = '\\';
        }
    }
#endif

    return pResult;
}

/* Plain name order, ignoring whether the entry is a directory. xx_fs_list_dir
 * hands entries back with directories first; re-sorting here is what keeps a
 * subdirectory's contents printed at the point its own name falls, which is
 * the order cdie has always produced. */
static int cdie_entry_name_cmp(const void *pLeft, const void *pRight)
{
    const xx_fs_entry_t *pA = *(const xx_fs_entry_t *const *)pLeft;
    const xx_fs_entry_t *pB = *(const xx_fs_entry_t *const *)pRight;

    return xx_rt_strcmp(pA->name, pB->name);
}

void cdie_find_files(const char *pPath, xx_list_t *pList, int bRecursive)
{
    xx_list_t entries;
    size_t nCount = 0;
    size_t i = 0;

    if (!pPath || !pList) {
        return;
    }

    if (xx_fs_is_file(pPath)) {
        char *pCopy = cdie_strdup(pPath);

        if (pCopy) {
            xx_list_append(pList, &pCopy);
        }
        return;
    }

    if (!xx_fs_is_dir(pPath)) {
        return;
    }

    if (!xx_list_init(&entries, sizeof(xx_fs_entry_t *), NULL)) {
        return;
    }
    if (!xx_fs_list_dir(pPath, &entries)) {
        nCount = xx_list_count(&entries);
        for (i = 0; i < nCount; i++) {
            xx_fs_entry_free(*(xx_fs_entry_t **)xx_list_at(&entries, i));
        }
        xx_list_cleanup(&entries);
        return;
    }

    nCount = xx_list_count(&entries);

    if (nCount > 1) {
        xx_rt_qsort(xx_list_at(&entries, 0), nCount, sizeof(xx_fs_entry_t *), cdie_entry_name_cmp);
    }

    for (i = 0; i < nCount; i++) {
        xx_fs_entry_t *pEntry = *(xx_fs_entry_t **)xx_list_at(&entries, i);

        if (!pEntry) {
            continue;
        }

        if (pEntry->type == XX_FS_ENTRY_FILE) {
            char *pCopy = cdie_strdup(pEntry->path);

            if (pCopy) {
                xx_list_append(pList, &pCopy);
            }
        } else if (bRecursive) {
            cdie_find_files(pEntry->path, pList, bRecursive);
        }

        xx_fs_entry_free(pEntry);
    }

    xx_list_cleanup(&entries);
}
