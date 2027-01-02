/* ANetCHECKERS -- files several nodes share. */
#ifndef AK_FILES_H
#define AK_FILES_H
#include <stdio.h>
void  make_dir(const char *path);
int   replace_file(const char *tmp, const char *path);  /* tmp takes path's place in one step */
/* To read a file several nodes share.  NULL and *bad 0: there is none yet.  *bad 1: it is
 * there and can't be read, so nothing may be written over it. */
FILE *open_kept(const char *path, int *bad);
void *lock_file(const char *path);                      /* waits up to 5 s; NULL = no luck */
void  unlock_file(void *lock);
void  safe_file_name(const char *name, char *out, size_t n);   /* readable, and never two names in one file */
#endif
