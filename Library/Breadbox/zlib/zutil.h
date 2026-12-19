/* zutil.h -- internal interface and configuration of the compression library
 * Copyright (C) 1995-1998 Jean-loup Gailly.
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

/* WARNING: this file should *not* be used by applications. It is part */
/* of the implementation of the compression library and is subject to */
/* change. Applications should only use zlib.h. */

/* @(#) $Id$ */

#ifndef _Z_UTIL_H
#define _Z_UTIL_H

#include "zlib.h"

#ifdef STDC
#  include <stddef.h>
#  include <Ansi/string.h>
#  include <Ansi/stdlib.h>
#endif
#ifdef NO_ERRNO_H
    extern int errno;
#else
#   include <errno.h>
#endif

/* Short type names of the library */
typedef unsigned char  uch;
typedef uch FAR uchf;
typedef unsigned short ush;
typedef ush FAR ushf;
typedef unsigned long  ulg;

#define ERR_MSG(err) zError(err) /* error path only; stable fixed strings */

/* Set the error text and return the error. Use it only when the state */
/* is known to be valid. */
#define ERR_RETURN(strm,err) \
  return (strm->msg = (char*)ERR_MSG(err), (err))

#include "zinternalconfig.h"

         /* functions */

#ifdef HAVE_STRERROR
   extern char *strerror(int);
#  define zstrerror(errnum) strerror(errnum)
#else
#  define zstrerror(errnum) ""
#endif

#if defined(SMALL_MEDIUM) && !defined(_MSC_VER) && !defined(__SC__)
 /* Keep the old fallback for segmented memory models of other compilers */
#  define NO_MEMCPY
#endif
#if defined(STDC) && !defined(HAVE_MEMCPY) && !defined(NO_MEMCPY)
#  define HAVE_MEMCPY
#endif
/* Memory functions: ansic routines or the own loops in ZUTIL.c */
#ifdef HAVE_MEMCPY
#  ifdef SMALL_MEDIUM /* MSDOS small or medium model */
#    define zmemcpy _fmemcpy
#    define zmemcmp _fmemcmp
#    define zmemzero(dest, len) _fmemset(dest, 0, len)
#  else
#    define zmemcpy memcpy
#    define zmemcmp memcmp
#    define zmemzero(dest, len) memset(dest, 0, len)
#  endif
#else
   extern void zmemcpy  OF((Bytef* dest, const Bytef* source, uInt len));
   extern int  zmemcmp  OF((const Bytef* s1, const Bytef* s2, uInt len));
   extern void zmemzero OF((Bytef* dest, uInt len));
#endif

/* Diagnostic functions. On GEOS, Assert is an EC check and the trace */
/* macros are EC warnings. */
#ifdef DEBUG
#  include <ansi/stdio.h>
   extern int z_verbose;
   extern void z_error(char *m);
#  ifdef __GEOS__
#    define Assert(cond,msg) {EC_ERROR_IF(!(cond), -1);}
#    define Trace(x) {EC_WARNING_IF(z_verbose>=0, -1);}
#    define Tracev(x) {EC_WARNING_IF(z_verbose>0, -1);}
#    define Tracevv(x) {EC_WARNING_IF(z_verbose>1, -1);}
#    define Tracec(c,x) {EC_WARNING_IF(z_verbose>0, -1);}
#    define Tracecv(c,x) {EC_WARNING_IF(z_verbose>1 && (c), -1);}
#  else
#    define Assert(cond,msg) {if(!(cond)) z_error(msg);}
#    define Trace(x) {if (z_verbose>=0) fprintf x ;}
#    define Tracev(x) {if (z_verbose>0) fprintf x ;}
#    define Tracevv(x) {if (z_verbose>1) fprintf x ;}
#    define Tracec(c,x) {if (z_verbose>0 && (c)) fprintf x ;}
#    define Tracecv(c,x) {if (z_verbose>1 && (c)) fprintf x ;}
#  endif
#else
#  define Assert(cond,msg)
#  define Trace(x)
#  define Tracev(x)
#  define Tracevv(x)
#  define Tracec(c,x)
#  define Tracecv(c,x)
#endif

/* Default allocation callbacks, see ZMEMORY.c */
voidpf zcalloc(voidpf opaque, uInt items, uInt size);
void zcfree(voidpf opaque, voidpf ptr);

#endif /* _Z_UTIL_H */
