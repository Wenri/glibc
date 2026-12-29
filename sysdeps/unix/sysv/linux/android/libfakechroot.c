/*
    libfakechroot -- fake chroot environment
    Copyright (c) 2003-2015 Piotr Roszatycki <dexter@debian.org>
    Copyright (c) 2007 Mark Eichin <eichin@metacarta.com>
    Copyright (c) 2006, 2007 Alexander Shishkin <virtuoso@slind.org>

    klik2 support -- give direct access to a list of directories
    Copyright (c) 2006, 2007 Lionel Tricon <lionel.tricon@free.fr>

    This library is free software; you can redistribute it and/or
    modify it under the terms of the GNU Lesser General Public
    License as published by the Free Software Foundation; either
    version 2.1 of the License, or (at your option) any later version.

    This library is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
    Lesser General Public License for more details.

    You should have received a copy of the GNU Lesser General Public
    License along with this library; if not, write to the Free Software
    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 02111-1307  USA
*/

#include <config.h>

#define _GNU_SOURCE

#include <stdarg.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <array_length.h>
#include <fd_to_filename.h>
#include <ldsodefs.h>

#include "wrapper.h"
#include "getcwd.h"
#include "readlink.h"

#include "path-tables.h"


/* List of environment variables to preserve on clearenv().

   ADAPTED FOR GLIBC -- not upstream fakechroot.  Upstream also preserved
   FAKEROOTKEY and FAKED_MODE (fakeroot, which nix-on-droid does not run) and
   LD_PRELOAD (this port IS the interposition now, so refusing to clear
   LD_PRELOAD is residue rather than a feature).  All three had zero readers in
   either tree; dropped.

   ANDROID_DEBUG is COUPLED to fakechroot_init below -- renaming one without the
   other silently changes which name survives clearenv().  */
const char * const preserve_env_list[] = {
    "ANDROID_DEBUG",
    "LD_LIBRARY_PATH"
};
const size_t preserve_env_list_count = sizeof preserve_env_list / sizeof preserve_env_list[0];


LOCAL bool fakechroot_real_names;
LOCAL bool fakechroot_debugging;

/* What holds for the whole process.  This may come before the libc has set
   environ.  */
static void CONSTRUCTOR fakechroot_init (int argc, char **argv, char **envp)
{
#ifdef SHARED
    const ElfW(Ehdr) *const program =
        (const void *) GL (dl_ns)[LM_ID_BASE]._ns_loaded->l_map_start;

    fakechroot_real_names = memcmp(program->e_ident, ELFMAG, SELFMAG) == 0
        && (program->e_flags & EF_ANDROID_REAL_NAMES) != 0;
#endif
    for (; *envp != NULL; envp++) {
        if (strncmp(*envp, "ANDROID_DEBUG=", 14) == 0)
            fakechroot_debugging = true;
    }
}


LOCAL int fakechroot_debug (const char *fmt, ...)
{
    int ret;
    char newfmt[2048];
    va_list ap;

    va_start(ap, fmt);

    snprintf(newfmt, sizeof(newfmt), PACKAGE ": %s\n", fmt);

    ret = vfprintf(stderr, newfmt, ap);
    va_end(ap);

    return ret;
}


/* PATH from its first name on: without the slashes and the "." in front.  */
static const char *first_name(const char *path)
{
    while (*path == '/' || (*path == '.' && (path[1] == '/' || path[1] == '\0')))
        path++;
    return path;
}


/* Whether NAME, a path without the slash in front, is DIR or something below
   it.  */
static bool is_below(const char *name, const char *dir)
{
    for (; *dir != '\0'; name++, dir++) {
        if (*name != *dir)
            return false;
        if (*name == '/')
            name += strspn(name, "/") - 1;
    }
    return *name == '\0' || *name == '/';
}


/* Whether NAME, likewise, is Android's and so real as it is.  */
static bool is_android(const char *name)
{
    size_t i = 0;

    while (!is_below(name, exclude_list[i])) {
        if (++i == array_length(exclude_list))
            return false;
    }
    for (i = 0; i < array_length(include_list); i++) {
        if (is_below(name, include_list[i]))
            return false;
    }
    return true;
}


LOCAL bool fakechroot_localdir(const char *path)
{
    return path != NULL && *path == '/' && is_android(first_name(path));
}


/* DIR, a slash and NAME in BUF, or NULL and ENAMETOOLONG.  Rejecting beats
   truncating: a truncated path can name a DIFFERENT EXISTING FILE.  */
static const char *join(const char *dir, const char *name, char *buf)
{
    const size_t dirlen = strlen(dir), size = strlen(name) + 1;

    if (dirlen + 1 + size > FAKECHROOT_PATH_MAX) {
        __set_errno(ENAMETOOLONG);
        return NULL;
    }
    char *const slash = __mempcpy(buf, dir, dirlen);
    *slash = '/';
    memcpy(slash + 1, name, size);
    return buf;
}


LOCAL const char *expand_chroot_rel_path(const char *path, char *buf)
{
    if (path == NULL || *path != '/' || fakechroot_localdir(path))
        return path;
    return join(ANDROID_BASE, path + 1, buf);
}


/* What follows in PATH where it is in the root for the last time, or NULL if it
   never is.  It starts DEPTH directories below the root.  */
static const char *behind_root(const char *path, size_t depth)
{
    const char *rest = depth == 0 ? path : NULL;

    if (strstr(path, "..") == NULL)
        return rest;
    while (*(path += strspn(path, "/")) != '\0') {
        const size_t len = strcspn(path, "/");

        if (len == 2 && path[0] == '.' && path[1] == '.')
            depth -= depth > 0;
        else if (len != 1 || path[0] != '.')
            depth++;
        path += len;
        if (depth == 0)
            rest = path;
    }
    return rest;
}


extern __typeof (getcwd) __android_next_getcwd;
extern __typeof (readlink) __android_next_readlink;

/* How many directories below the root PATH, a relative one, starts at DIRFD, or
   -1 if it cannot come to the root from there.  */
static ssize_t depth_of_start(int dirfd, const char *path)
{
    char dir[FAKECHROOT_PATH_MAX];
    const char *name;
    ssize_t depth = 0;
    int saved_errno = errno;

    /* That takes a "..", or the name of one of Android's directories if this is
       the root.  Where it is costs a system call to know.  */
    if (!is_android(first_name(path)) && strstr(path, "..") == NULL)
        return -1;

    if (dirfd == AT_FDCWD) {
        if (nextcall(getcwd)(dir, sizeof dir) == NULL)
            dir[0] = '\0';
    }
    else {
        struct fd_to_filename link;
        ssize_t n = dirfd < 0 ? -1
            : nextcall(readlink)(__fd_to_filename(dirfd, &link), dir, sizeof dir - 1);

        dir[n < 0 ? 0 : n] = '\0';
    }
    __set_errno(saved_errno);

    /* Outside of the root the kernel's names are the ones that count, and so
       they are where chroot_name() leaves them alone.  */
    name = chroot_name(dir);
    if (name == NULL)
        return -1;
    for (; *(name += strspn(name, "/")) != '\0'; name += strcspn(name, "/"))
        depth++;
    return depth;
}


LOCAL const char *expand_chroot_path_at(int dirfd, const char *path, char *buf)
{
    const char *rest, *name;
    ssize_t depth = 0;

    if (path == NULL)
        return NULL;
    if (*path != '/' && (depth = depth_of_start(dirfd, path)) < 0)
        return path;
    if ((rest = behind_root(path, depth)) == NULL)
        return path;

    name = first_name(rest);
    if (!is_android(name))
        return join(ANDROID_BASE, name, buf);
    return name > rest ? name - 1 : join("", name, buf);
}


/* ADAPTED FOR GLIBC -- not upstream fakechroot.  fakechroot_try_cmd_subst and
   its FAKECHROOT_CMD_SUBST parser lived here and had ZERO callers -- in this
   tree and in the vendor tree alike.  Upstream fork commit 2e7dffc, "Remove
   environment variable support, use compile-time constants only", deleted every
   call site and left the function behind; man/fakechroot.pod still documents the
   variable, which is that commit's stale documentation, not a live feature.
   Removed here rather than re-imported, along with the now-unused
   #include "strchrnul.h" it was the only user of.  Do not restore either on a
   re-import without first restoring a caller.  */
