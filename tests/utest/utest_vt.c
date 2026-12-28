/*------------------------------------------------------------------------------
 * tests : virtual console output of rtkrcv (apps/rtkrcv/vt.c)
 *
 * Coverage: vt_printf() cuts output longer than its line buffer instead of
 * overflowing it, and vt_puts() writes a '%' as it is (#793). A console whose
 * client does not read waits without losing output, and a stop request ends the
 * wait (#792; argument "stop", a test of its own because it needs threads).
 *
 * Explicit CHECK macro (not assert) so it is robust under -DNDEBUG.
 *----------------------------------------------------------------------------*/
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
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

#define NLINE 200000 /* lines of 10 characters: more than a socket buffers */

typedef struct {
    vt_t* vt;
    atomic_int done;
    int stat;
} writer_t;

/* write lines until all are written or the console fails */
static void* write_lines(void* arg) {
    writer_t* writer = (writer_t*)arg;
    int i;

    for (i = 0, writer->stat = 1; i < NLINE && writer->stat; i++) {
        writer->stat = vt_printf(writer->vt, "%08d\n", i);
    }
    atomic_store(&writer->done, 1);
    return NULL;
}
static void* sleep_minute(void* arg) {
    writer_t* writer = (writer_t*)arg;

    vt_sleep(writer->vt, 60000);
    atomic_store(&writer->done, 1);
    return NULL;
}
/* wait up to 5 s for the end of the thread */
static int ended(writer_t* writer) {
    int i;
    for (i = 0; i < 500 && !atomic_load(&writer->done); i++) {
        sleepms(10);
    }
    return atomic_load(&writer->done);
}
static void test_stop(void) {
    static char buff[NLINE * 10 + 16];
    char line[16], c;
    atomic_int stop;
    writer_t writer = {0};
    pthread_t thread;
    size_t n = 0;
    ssize_t nr;
    int i, sv[2], ok;

    atomic_init(&stop, VT_RUN);
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) || !(writer.vt = vt_open(sv[0], ""))) {
        CHECK(0, "stop: setup");
        return;
    }
    writer.vt->stop = &stop;
    CHECK(read(sv[1], buff, 6) == 6, "stop: telnet options");

    /* a client that reads late gets everything */
    if (pthread_create(&thread, NULL, write_lines, &writer)) {
        CHECK(0, "stop: thread");
        return;
    }
    sleepms(300);
    CHECK(!atomic_load(&writer.done), "late reader: the console waits");
    while (n < NLINE * 10 && (nr = read(sv[1], buff + n, sizeof(buff) - n)) > 0) {
        n += (size_t)nr;
    }
    pthread_join(thread, NULL);
    for (i = 0, ok = n == NLINE * 10; i < NLINE && ok; i++) {
        sprintf(line, "%08d\r\n", i);
        ok = !memcmp(buff + i * 10, line, 10);
    }
    CHECK(writer.stat && ok, "late reader: nothing lost");

    /* a client that does not read: the stop request ends the wait */
    atomic_store(&writer.done, 0);
    if (pthread_create(&thread, NULL, write_lines, &writer)) {
        CHECK(0, "stop: thread");
        return;
    }
    sleepms(300);
    CHECK(!atomic_load(&writer.done), "no reader: the console waits");
    atomic_store(&stop, VT_NOWAIT);
    CHECK(ended(&writer) && !writer.stat, "no reader: VT_NOWAIT ends the wait");
    pthread_join(thread, NULL);
    CHECK(vt_getc(writer.vt, &c) && !vt_stopped(writer.vt), "VT_NOWAIT: input goes on");
    CHECK(read(sv[1], buff, sizeof(buff)) > 0 && vt_puts(writer.vt, "x"), "VT_NOWAIT: output that fits goes on");

    /* VT_STOP ends input, output and waits */
    atomic_store(&stop, VT_RUN);
    atomic_store(&writer.done, 0);
    if (pthread_create(&thread, NULL, sleep_minute, &writer)) {
        CHECK(0, "stop: thread");
        return;
    }
    sleepms(50);
    atomic_store(&stop, VT_STOP);
    CHECK(ended(&writer), "VT_STOP: vt_sleep() ends");
    pthread_join(thread, NULL);
    CHECK(!vt_puts(writer.vt, "x"), "VT_STOP: no output");
    CHECK(!vt_getc(writer.vt, &c) && vt_stopped(writer.vt), "VT_STOP: no input");
    vt_close(writer.vt);
    close(sv[1]);
}

static void test_text(void) {
    static char out[MAXBUFF * 3];
    vt_t* vt = (vt_t*)calloc(1, sizeof(vt_t));
    FILE* fp = tmpfile();
    size_t n;

    if (!vt || !fp) {
        CHECK(0, "setup");
        return;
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
}

int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "stop")) {
        test_stop();
    } else {
        test_text();
    }
    printf("%s\n", fails ? "FAILED" : "OK");
    return fails ? 1 : 0;
}
