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
#include "rtklib.h"

#ifdef _WIN32
typedef SOCKET vt_socket_t;
#define VT_INVALID_SOCKET INVALID_SOCKET
#else
#include <termios.h>
typedef int vt_socket_t;
#define VT_INVALID_SOCKET (-1)
#endif

#define MAXBUFF 4096 /* size of line buffer */
#define MAXHIST 256  /* size of history buffer */

/* type definitions ----------------------------------------------------------*/
typedef struct vt_tag { /* virtual console type */
    int state;          /* state(0:close,1:open) */
    int type;           /* type (0:dev,1:telnet) */
    vt_socket_t socket; /* remote console socket */
#ifdef _WIN32
    HANDLE in, out; /* local console handles */
    DWORD input_mode, output_mode;
    char pending_input[2];
    int pending_count;
#else
    int in, out;        /* local terminal descriptors */
    struct termios tio; /* original terminal attribute */
#endif
    int n, nesc;         /* number of line buffer/escape */
    int cur;             /* cursor position */
    int cur_h;           /* current history */
    int brk;             /* break status */
    int blind;           /* blind inpu mode */
    char buff[MAXBUFF];  /* line buffer */
    char esc[8];         /* escape buffer */
    char* hist[MAXHIST]; /* history buffer */
    FILE* logfp;         /* log file pointer */
} vt_t;

/* function prototypes -------------------------------------------------------*/
extern vt_t* vt_open(vt_socket_t sock, const char* dev);
extern void vt_close(vt_t* vt);
extern int vt_getc(vt_t* vt, char* c);
extern int vt_gets(vt_t* vt, char* buff, int n);
extern int vt_putc(vt_t* vt, char c);
extern int vt_puts(vt_t* vt, const char* buff);
extern int vt_printf(vt_t* vt, const char* format, ...);
extern int vt_chkbrk(vt_t* vt);
extern int vt_openlog(vt_t* vt, const char* file);
extern void vt_closelog(vt_t* vt);

#endif /* VT_H */
