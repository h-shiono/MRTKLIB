/*------------------------------------------------------------------------------
 * mrtk_cb_showmsg.c : default showmsg() for programs that do not define one
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
/**
 * @file mrtk_cb_showmsg.c
 * @brief Default showmsg(): prints nothing and never asks to abort.
 *
 * postpos() and convrnx() report progress through showmsg(), settspan() and
 * settime(), which a program may define itself (the mrtk application does).
 * Each default is alone in its own object file: the linker takes a member of
 * the static library only for a symbol that is still undefined, so a program
 * can replace any one of the three and keep the defaults of the others. Do
 * not add anything else to this file: a second symbol here would pull this
 * object in next to the program's own showmsg() and give a duplicate symbol.
 */

#include "mrtklib/mrtk_const.h"

int showmsg(const char* format, ...) {
    (void)format;
    return 0;
}
