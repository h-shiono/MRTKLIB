/*------------------------------------------------------------------------------
 * tests : virtual console output of rtkrcv (apps/rtkrcv/vt.c)
 *
 * Coverage: vt_printf() cuts output longer than its line buffer instead of
 * overflowing it, and vt_puts() writes a '%' as it is (#793).
 *
 * Explicit CHECK macro (not assert) so it is robust under -DNDEBUG.
 *----------------------------------------------------------------------------*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "vt.h"

static int fails = 0;

#define CHECK(cond, msg)                 \
    do {                                 \
        if (!(cond)) {                   \
            printf("FAIL: %s\n", (msg)); \
            fails++;                     \
        } else {                         \
            printf("ok  : %s\n", (msg)); \
        }                                \
    } while (0)

/* read back what the console wrote and empty the file */
static size_t take(FILE* fp, char* buff, size_t size) {
    size_t n;

    rewind(fp);
    n = fread(buff, 1, size - 1, fp);
    buff[n] = '\0';
    rewind(fp);
    if (ftruncate(fileno(fp), 0)) {
        return 0;
    }
    return n;
}

int main(void) {
    static char out[MAXBUFF * 3];
    vt_t* vt = (vt_t*)calloc(1, sizeof(vt_t));
    FILE* fp = tmpfile();
    size_t n;

    if (!vt || !fp) {
        printf("FAIL: setup\n");
        return 1;
    }
    vt->state = 1;
    vt->out = fileno(fp);

    CHECK(vt_printf(vt, "%s %d\n", "abc", 12), "short line: status");
    take(fp, out, sizeof(out));
    CHECK(!strcmp(out, "abc 12\r\n"), "short line: text");

    CHECK(vt_printf(vt, "%*d", MAXBUFF, 7), "full line: status");
    n = take(fp, out, sizeof(out));
    CHECK(n == MAXBUFF && out[n - 1] == '7', "full line: not cut");

    CHECK(vt_printf(vt, "%-*d", MAXBUFF + 1000, 7), "long line: status");
    n = take(fp, out, sizeof(out));
    CHECK(n == MAXBUFF && out[0] == '7', "long line: cut to MAXBUFF");

    CHECK(vt_puts(vt, "100% %s %5000d\n"), "puts: status");
    take(fp, out, sizeof(out));
    CHECK(!strcmp(out, "100% %s %5000d\r\n"), "puts: '%' unchanged");

    fclose(fp);
    free(vt);
    printf("%s\n", fails ? "FAILED" : "OK");
    return fails ? 1 : 0;
}
