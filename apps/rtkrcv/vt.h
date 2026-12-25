/*------------------------------------------------------------------------------
 * vt.h : header file for virtual console
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 * Copyright (C) 2023-2025 Cabinet Office, Japan
 * Copyright (C) 2024-2025 Lighthouse Technology & Consulting Co. Ltd.
 * Copyright (C) 2023-2025 Japan Aerospace Exploration Agency
 * Copyright (C) 2023-2025 TOSHIBA ELECTRONIC TECHNOLOGIES CORPORATION
 * Copyright (C) 2014 T.SUZUKI
 * Copyright (C) 2007-2023 T.TAKASU
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * version : $Revision:$ $Date:$
 * history : 2015/01/11 1.0  separated from rtkrcv.c
 *-----------------------------------------------------------------------------*/
#ifndef VT_H
#define VT_H
#include <stdatomic.h>
#include <termios.h>

#include "rtklib.h"

#define MAXBUFF 4096 /* size of line buffer */
#define MAXHIST 256  /* size of history buffer */

/* stop requests to a console (vt_t.stop) */
#define VT_RUN 0    /* none */
#define VT_NOWAIT 1 /* output that would have to wait for the terminal or client fails */
#define VT_STOP 2   /* input and output fail, waits end */

/* type definitions ----------------------------------------------------------*/
typedef struct vt_tag {  /* virtual console type */
    int state;           /* state(0:close,1:open) */
    int type;            /* type (0:dev,1:telnet) */
    int in, out;         /* input/output file descriptor */
    int n, nesc;         /* number of line buffer/escape */
    int cur;             /* cursor position */
    int cur_h;           /* current history */
    int brk;             /* break status */
    int blind;           /* blind inpu mode */
    struct termios tio;  /* original terminal attribute */
    char buff[MAXBUFF];  /* line buffer */
    char esc[8];         /* escape buffer */
    char* hist[MAXHIST]; /* history buffer */
    FILE* logfp;         /* log file pointer */
    /* stop request set by another thread (VT_RUN, VT_NOWAIT or VT_STOP; NULL:
     * none). The flag must outlive the vt. */
    const atomic_int* stop;
} vt_t;

/* function prototypes -------------------------------------------------------*/
extern vt_t* vt_open(int sock, const char* dev);
extern void vt_close(vt_t* vt);
extern int vt_getc(vt_t* vt, char* c);
extern int vt_gets(vt_t* vt, char* buff, int n);
extern int vt_putc(vt_t* vt, char c);
extern int vt_puts(vt_t* vt, const char* buff);
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 2, 3)))
#endif
extern int vt_printf(vt_t* vt, const char* format, ...);
extern int vt_stopped(const vt_t* vt);
extern void vt_sleep(const vt_t* vt, int ms);
extern int vt_chkbrk(vt_t* vt);
extern int vt_openlog(vt_t* vt, const char* file);
extern void vt_closelog(vt_t* vt);

#endif /* VT_H */
