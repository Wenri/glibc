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
/* pwd.h, dlfcn.h and setenv.h were vendor-inherited and unused here: no
   getpw*, no dlsym, no setenv in this file.  */
#include <fd_to_filename.h>

#include "wrapper.h"
#include "getcwd.h"
#include "readlink.h"

/* Compile-time exclude list from configure --with-android-exclude-path */
#if defined(ANDROID_PATH_TABLES)
/* Compiled into glibc: the tables are pre-expanded into path-tables.h, which is
   CHECKED IN beside this file rather than generated at build time.  Its source
   of truth is common/pkgs/android-fakechroot.nix (excludePath / includePath),
   and verify-fc.sh check 6 compares the two -- drift there silently changes
   which paths get translated, moves no symbol and fails no build, so it is the
   most consequential thing in the port and the least visible.

   The Boost.PP path below is left intact and stays: it is header-only and
   clean, and it is what lets this file still build in fakechroot's own tree.  */
#include "path-tables.h"
#elif defined(EXCLUDE_PATH_SEQ)
#include <boost/preprocessor/seq/for_each.hpp>
#include <boost/preprocessor/seq/size.hpp>

#define EXCLUDE_PATH_ELEM(r, data, elem) elem,
#define EXCLUDE_LENGTH_ELEM(r, data, elem) sizeof(elem) - 1,

static const char * const exclude_list[] = {
    BOOST_PP_SEQ_FOR_EACH(EXCLUDE_PATH_ELEM, _, EXCLUDE_PATH_SEQ)
};
static const size_t exclude_length[] = {
    BOOST_PP_SEQ_FOR_EACH(EXCLUDE_LENGTH_ELEM, _, EXCLUDE_PATH_SEQ)
};
static const size_t exclude_max = BOOST_PP_SEQ_SIZE(EXCLUDE_PATH_SEQ);
#else
#error "ANDROID_EXCLUDE_PATH must be set at configure time"
#endif

/* Compile-time include list (overrides excludes) from configure */
#if defined(ANDROID_PATH_TABLES)
/* provided by path-tables.h above */
#elif defined(INCLUDE_PATH_SEQ)
static const char * const include_list[] = {
    BOOST_PP_SEQ_FOR_EACH(EXCLUDE_PATH_ELEM, _, INCLUDE_PATH_SEQ)
};
static const size_t include_length[] = {
    BOOST_PP_SEQ_FOR_EACH(EXCLUDE_LENGTH_ELEM, _, INCLUDE_PATH_SEQ)
};
static const size_t include_max = BOOST_PP_SEQ_SIZE(INCLUDE_PATH_SEQ);
#else
#error "ANDROID_INCLUDE_PATH must be set at configure time"
#endif


/* List of environment variables to preserve on clearenv().

   ADAPTED FOR GLIBC -- not upstream fakechroot.  Upstream also preserved
   FAKEROOTKEY and FAKED_MODE (fakeroot, which nix-on-droid does not run) and
   LD_PRELOAD (this port IS the interposition now, so refusing to clear
   LD_PRELOAD is residue rather than a feature).  All three had zero readers in
   either tree; dropped.

   ANDROID_DEBUG is COUPLED to the getenv in fakechroot_debug below -- renaming
   one without the other silently changes which name survives clearenv().  */
const char * const preserve_env_list[] = {
    "ANDROID_DEBUG",
    "LD_LIBRARY_PATH"
};
const size_t preserve_env_list_count = sizeof preserve_env_list / sizeof preserve_env_list[0];


LOCAL int fakechroot_debug (const char *fmt, ...)
{
    int ret;
    char newfmt[2048];
    va_list ap;

    /* Check ANDROID_DEBUG BEFORE va_start to avoid undefined behavior.
     * Calling va_start without va_end is undefined behavior that can
     * corrupt the stack/heap on some architectures.
     * Coupled to the preserve_env_list entry above. */
    if (!getenv("ANDROID_DEBUG"))
        return 0;

    va_start(ap, fmt);

    snprintf(newfmt, sizeof(newfmt), PACKAGE ": %s\n", fmt);

    ret = vfprintf(stderr, newfmt, ap);
    va_end(ap);

    return ret;
}



/* Check if path matches any prefix in the given list */
static inline bool match_prefix_list(const char *v_path, size_t len,
                                     const char * const *list, const size_t *lengths, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        const size_t prefix_len = lengths[i];

        /* Path must be at least as long as the prefix */
        if (len < prefix_len)
            continue;

        /* Check prefix match */
        if (strncmp(list[i], v_path, prefix_len) != 0)
            continue;

        /* Match if exact or followed by '/' */
        if (len == prefix_len || v_path[prefix_len] == '/')
            return true;
    }
    return false;
}


/* Decide for an absolute path.  */
static inline bool localdir_decide(const char *v_path)
{
    const size_t len = strlen(v_path);

    /* Include list overrides exclude list */
    if (match_prefix_list(v_path, len, include_list, include_length, include_max))
        return false;  /* NOT local, should translate */

    /* Check exclude list (tail call) */
    return match_prefix_list(v_path, len, exclude_list, exclude_length, exclude_max);
}


/* Whether PATH, an absolute one, is real as it is: on the exclude list and not
   on the include list.  A relative one is not known to be, see below.  */
LOCAL bool fakechroot_localdir(const char *p_path)
{
    if (!p_path || p_path[0] != '/')
        return false;

    return localdir_decide(p_path);
}


/* Whether the kernel could resolve PATH, a relative one, to something else
   than its name in here means.  That takes passing through the root: by a ".."
   that climbs to it, or by beginning there with the name of one of Android's
   directories.  Whether it begins there costs a system call to know, so this
   only says whether it could.  */
static bool relative_meets_root(const char *path)
{
    const char *p = path;
    size_t len, i;

    while (p[0] == '.' && p[1] == '/') {
        for (p += 2; *p == '/'; p++);
    }

    len = strcspn(p, "/");
    for (i = 0; len > 0 && i < exclude_max; i++) {
        const char *name = exclude_list[i] + 1;

        if (strncmp(name, p, len) == 0 && (name[len] == '\0' || name[len] == '/'))
            return true;
    }

    for (; (p = strstr(p, "..")) != NULL; p += 2) {
        if ((p == path || p[-1] == '/') && (p[2] == '/' || p[2] == '\0'))
            return true;
    }
    return false;
}


/* Whether PATH, followed by name from the directory NAME in here, comes to the
   root: it starts there, or its ".." climb as far.  */
static bool relative_reaches_root(const char *name, const char *path)
{
    const char *p;
    long depth = 0;

    for (p = name; *p != '\0'; p++) {
        if (p[0] == '/' && p[1] != '/' && p[1] != '\0')
            depth++;
    }
    if (depth == 0)
        return true;

    for (p = path; *p != '\0'; p += strspn(p, "/")) {
        const size_t len = strcspn(p, "/");

        if (len == 2 && p[0] == '.' && p[1] == '.') {
            if (--depth == 0)
                return true;
        }
        else if (len > 1 || p[0] != '.')
            depth++;
        p += len;
    }
    return false;
}


extern __typeof (getcwd) __android_next_getcwd;
extern __typeof (readlink) __android_next_readlink;

/* The real path for PATH, a relative one, that starts at DIRFD: PATH itself
   where that is right, which wrapper.h explains.  */
LOCAL const char *fakechroot_expand_relative(int dirfd, const char *path, char *buf)
{
    char dir[FAKECHROOT_PATH_MAX];
    const char *name;
    size_t len;
    int saved_errno = errno;

    if (!relative_meets_root(path))
        return path;

    /* Where it starts.  If the kernel does not say, the path is its to judge
       as well.  */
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
       they are where chroot_name() leaves them alone.  Inside, the kernel
       walks the path as we would until it comes to the root, which it does
       not know: there ".." has to stop and Android's directories begin.  */
    if (dir[0] != '/' || (name = chroot_name(dir)) == NULL
        || !relative_reaches_root(name, path))
        return path;

    len = strlen(name);
    if (len + 1 + strlen(path) >= FAKECHROOT_PATH_MAX) {
        __set_errno(ENAMETOOLONG);
        return NULL;
    }
    memcpy(buf, name, len);
    buf[len] = '/';
    strcpy(buf + len + 1, path);
    dedotdot(buf);
    return expand_chroot_rel_path(buf, buf);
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
