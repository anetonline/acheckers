/* ANetCHECKERS -- files several nodes share.  See files.h. */
#if !defined(_WIN32) && !defined(__FreeBSD__) && !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "files.h"
#include <errno.h>
#include <stdint.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

void make_dir(const char *path)
{
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0755);
#endif
}

int replace_file(const char *tmp, const char *path)
{
#ifdef _WIN32
    int i;
    for (i = 0; i < 40; i++) {           /* another node may have it open for a moment */
        if (MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 1;
        Sleep(50);
    }
#else
    if (rename(tmp, path) == 0) return 1;
#endif
    remove(tmp);
    return 0;
}

FILE *open_kept(const char *path, int *bad)
{
    int i, e = 0;
    for (i = 0; i < 20; i++) {
        FILE *f = fopen(path, "r");
        if (f) { *bad = 0; return f; }
        e = errno;
        if (e == ENOENT) break;
#ifdef _WIN32
        Sleep(50);
#else
        { struct timespec ts = { 0, 50000000 }; nanosleep(&ts, NULL); }
#endif
    }
    *bad = e != ENOENT;
    return NULL;
}

/* The system drops the lock if the door dies, so none is ever left behind. */
void *lock_file(const char *path)
{
    int i;
#ifdef _WIN32
    for (i = 0; i < 100; i++) {
        HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) return h;
        Sleep(50);
    }
    return NULL;
#else
    int fd = open(path, O_RDWR | O_CREAT, 0644);
    struct flock l = { 0 };
    if (fd < 0) return NULL;
    l.l_type = F_WRLCK; l.l_whence = SEEK_SET;
    for (i = 0; i < 100; i++) {
        struct timespec ts = { 0, 50000000 };
        if (fcntl(fd, F_SETLK, &l) == 0) return (void *)(intptr_t)(fd + 1);
        nanosleep(&ts, NULL);
    }
    close(fd);
    return NULL;
#endif
}

void unlock_file(void *lock)
{
    if (!lock) return;
#ifdef _WIN32
    CloseHandle((HANDLE)lock);
#else
    close((int)((intptr_t)lock - 1));
#endif
}
void safe_file_name(const char *name, char *out, size_t n)          /* as 1.0.x did it */
{
    char base[24];
    size_t i = 0;
    unsigned long h = 2166136261UL;
    const char *p;
    for (p = name; *p; p++) h = ((h ^ (unsigned char)*p) * 16777619UL) & 0xffffffffUL;
    for (p = name; *p && i + 1 < sizeof base; p++) {
        char c = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p;
        base[i++] = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : '_';
    }
    base[i] = 0;
    snprintf(out, n, "%s-%08lx", base, h);
}
