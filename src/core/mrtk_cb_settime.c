/*------------------------------------------------------------------------------
 * mrtk_cb_settime.c : default settime() for programs that do not define one
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
/**
 * @file mrtk_cb_settime.c
 * @brief Default settime(): does nothing.
 *
 * One default per object file, so that a program can replace any of
 * showmsg(), settspan() and settime() alone (see mrtk_cb_showmsg.c). Do not
 * add anything else to this file.
 */

#include "mrtklib/mrtk_const.h"

void settime(gtime_t time) { (void)time; }
