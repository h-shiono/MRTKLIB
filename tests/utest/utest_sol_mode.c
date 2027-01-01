/*------------------------------------------------------------------------------
 * utest_sol_mode.c : positioning mode in the solution header (#864)
 *
 * outprcopts() looks up "% pos mode" in a table. The table had no name for
 * ppp-rtk, ssr2osr and ssr2osr-fixed and ended before vrs-rtk. Every mode that
 * pos1-posmode accepts must have a name there, so that a new mode cannot be
 * added to the option alone.
 *
 * Explicit checks, not assert(), so the test also runs under -DNDEBUG.
 *-----------------------------------------------------------------------------*/
#include <stdio.h>
#include <string.h>

#include "mrtklib/mrtk_options.h"
#include "mrtklib/rtklib.h"

static int fails = 0;

/* mode name in the header that outprcopts() writes for a mode */
static const char* header_mode(int mode) {
    static const char key[] = "% pos mode  : ";
    static char buff[MAXSOLMSG + 1];
    prcopt_t opt = prcopt_default;
    char* name;

    opt.mode = mode;
    buff[outprcopts((uint8_t*)buff, &opt)] = '\0';
    if (!(name = strstr(buff, key))) {
        return "";
    }
    name += strlen(key);
    name[strcspn(name, "\r\n")] = '\0';
    return name;
}
static void check_name(int mode, const char* expected) {
    const char* name = header_mode(mode);

    if (strcmp(name, expected)) {
        printf("FAIL: mode %d is \"%s\" in the header, expected \"%s\"\n", mode, name, expected);
        fails++;
    }
}
int main(void) {
    const opt_t* opt = searchopt("pos1-posmode", sysopts);
    const char* name;
    char key[16];
    int mode;

    if (!opt) {
        printf("FAIL: no option pos1-posmode\n");
        return 1;
    }
    /* the option lists its values as "0:single,1:dgps,..." */
    for (mode = 0;; mode++) {
        snprintf(key, sizeof(key), mode ? ",%d:" : "%d:", mode);
        if (!strstr(opt->comment, key)) {
            break;
        }
        name = header_mode(mode);
        if (!*name || !strcmp(name, "?")) {
            printf("FAIL: mode %d has no name in the header\n", mode);
            fails++;
        }
    }
    if (mode <= PMODE_VRS_RTK) {
        printf("FAIL: pos1-posmode lists %d modes\n", mode);
        fails++;
    }
    check_name(PMODE_SINGLE, "Single");
    check_name(PMODE_PPP_FIXED, "PPP Fixed");
    check_name(PMODE_PPP_RTK, "PPP-RTK");
    check_name(PMODE_SSR2OSR, "SSR2OSR");
    check_name(PMODE_SSR2OSR_FIXED, "SSR2OSR-fixed");
    check_name(PMODE_VRS_RTK, "VRS-RTK");

    /* a value that is no mode does not index the table */
    check_name(-1, "?");
    check_name(mode, "?");

    if (fails) {
        printf("utest_sol_mode: %d FAILED\n", fails);
        return 1;
    }
    printf("utest_sol_mode: all passed (%d modes)\n", mode);
    return 0;
}
