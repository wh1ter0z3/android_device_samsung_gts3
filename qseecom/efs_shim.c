// SPDX-License-Identifier: BSD-3-Clause
/*
 * LD_PRELOAD shim for the tablet's qseecomd: its file listeners serve the
 * TrustZone apps files under /efs (the Widevine keybox among them), a
 * directory the system image doesn't have. Paths there are mapped to the
 * EFS partition that gsi-init mounts read only under /vendor/firmware/.part.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FROM	"/efs"
#define TO	"/vendor/firmware/.part/efs"

static const char *map(const char *p, char *buf, size_t len)
{
	size_t n = sizeof(FROM) - 1;

	if (!p || strncmp(p, FROM, n) || (p[n] && p[n] != '/'))
		return p;
	if ((size_t)snprintf(buf, len, TO "%s", p + n) >= len)
		return p;
	return buf;
}

#define REAL(name) \
	static __typeof__(name) *real; \
	if (!real) real = (__typeof__(name) *)dlsym(RTLD_NEXT, #name)

int open(const char *p, int flags, ...)
{
	char b[512];
	mode_t mode = 0;
	REAL(open);

	if (flags & (O_CREAT | O_TMPFILE)) {
		va_list ap;
		va_start(ap, flags);
		mode = va_arg(ap, int);
		va_end(ap);
	}
	return real(map(p, b, sizeof(b)), flags, mode);
}

int __open_2(const char *p, int flags)
{
	char b[512];
	REAL(__open_2);
	return real(map(p, b, sizeof(b)), flags);
}

int openat(int dfd, const char *p, int flags, ...)
{
	char b[512];
	mode_t mode = 0;
	REAL(openat);

	if (flags & (O_CREAT | O_TMPFILE)) {
		va_list ap;
		va_start(ap, flags);
		mode = va_arg(ap, int);
		va_end(ap);
	}
	return real(dfd, map(p, b, sizeof(b)), flags, mode);
}

int __openat_2(int dfd, const char *p, int flags)
{
	char b[512];
	REAL(__openat_2);
	return real(dfd, map(p, b, sizeof(b)), flags);
}

FILE *fopen(const char *p, const char *m)
{
	char b[512];
	REAL(fopen);
	return real(map(p, b, sizeof(b)), m);
}

int stat(const char *p, struct stat *st)
{
	char b[512];
	REAL(stat);
	return real(map(p, b, sizeof(b)), st);
}

int lstat(const char *p, struct stat *st)
{
	char b[512];
	REAL(lstat);
	return real(map(p, b, sizeof(b)), st);
}

int fstatat(int dfd, const char *p, struct stat *st, int flags)
{
	char b[512];
	REAL(fstatat);
	return real(dfd, map(p, b, sizeof(b)), st, flags);
}

int access(const char *p, int mode)
{
	char b[512];
	REAL(access);
	return real(map(p, b, sizeof(b)), mode);
}

DIR *opendir(const char *p)
{
	char b[512];
	REAL(opendir);
	return real(map(p, b, sizeof(b)));
}
