/* Which paths are Android's: the policy of the translation in libfakechroot.c.

   THIS FILE IS THE SOURCE OF TRUTH, and nothing cross-checks it.  Go has a copy
   for the system calls that its programs make themselves
   (nix-on-droid/common/patches/go-*-android-app-root.patch): change both.

   The names have no slash in front.  One matches as a whole, before a '/' or the
   end.  That is also what makes translation IDEMPOTENT: a path that has been
   translated begins with ANDROID_BASE, which is below "data", and is left alone.
   The canonical app id is stock Termux's with ".nix" behind it, so the entry for
   stock Termux below does not match it, and no other app id either.  */

#ifndef _FAKECHROOT_PATH_TABLES_H
#define _FAKECHROOT_PATH_TABLES_H

/* The directories in Android's root.  */
static const char * const exclude_list[] = {
    "3rdmodem",
    "acct",
    "apex",
    "android",
    "bugreports",
    "cache",
    "config",
    "d",
    "data",
    "data_mirror",
    "debug_ramdisk",
    "dev",
    "linkerconfig",
    "log",
    "metadata",
    "mnt",
    "odm",
    "odm_dlkm",
    "oem",
    "proc",
    "product",
    "sdcard",
    "storage",
    "sys",
    "system",
    "system_ext",
    "vendor",
    "vendor_dlkm",
};

/* What of that is in here all the same.  The second is for programs of stock
   Termux, by its app id, and deliberately NOT rewritten when this tree is built
   for a different nix-on-droid app id.  */
static const char * const include_list[] = {
    "dev/shm",
    "data/data/com.termux",
};

#endif
