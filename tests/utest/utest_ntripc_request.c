/* The caster's level-2 messages for a rejected request carry no part of the
 * request, which may hold a client's credentials. Includes mrtk_stream.c to
 * reach the private rsp_ntripc(). The responses go to an unconnected UDP
 * socket, where send() fails without SIGPIPE: FD_SET() of glibc aborts on -1.
 * Winsock is not started, so on Windows socket() fails, and its fd_set takes
 * the invalid socket. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/stream/mrtk_stream.c"

static char received[4 * MRTK_TRACE_SINK_MSGLEN];

static void sink(void* arg, int level, const char* msg) {
    (void)arg;
    (void)level;
    strncat(received, msg, sizeof(received) - strlen(received) - 1);
}

/* expected: the level-2 message for the request */
static int check(const char* request, const char* expected) {
    static ntripc_t ntripc;
    static tcpsvr_t tcp;
    int failed;

    memset(&ntripc, 0, sizeof(ntripc));
    memset(&tcp, 0, sizeof(tcp));
    received[0] = '\0';
    strcpy(ntripc.mntpnt, "MNT");
    tcp.cli[0].sock = socket(AF_INET, SOCK_DGRAM, 0);
#ifndef _WIN32
    if (tcp.cli[0].sock < 0) return 1;
#endif
    ntripc.tcp = &tcp;
    ntripc.con[0].nb = (int)strlen(request);
    memcpy(ntripc.con[0].buff, request, (size_t)ntripc.con[0].nb);

    rsp_ntripc(&ntripc, 0);

    failed = !strstr(received, expected) || strstr(received, "secretpw");
    if (failed) fprintf(stderr, "unexpected level-2 messages:\n%s", received);
    return failed;
}

int main(void) {
    char longurl[512];
    mrtk_ctx_t* ctx = mrtk_ctx_create();
    int failures = 0;

    if (!ctx || !tracesink(ctx, sink, NULL) || !tracesinklevel(ctx, 2)) return 2;
    g_mrtk_ctx = ctx;
    failures +=
        check("GET /OTHER?token=secretpw HTTP/1.1\r\nUser-Agent: NTRIP test\r\n\r\n", "rsp_ntripc: no mountpoint\n");
    /* absolute URI: the mountpoint taken after the first '/' holds the user info */
    failures += check("GET http://user:secretpw@host:2101/MNT HTTP/1.1\r\nUser-Agent: NTRIP test\r\n\r\n",
                      "rsp_ntripc: no mountpoint\n");
    /* url[] takes 255 characters; sscanf() puts the rest of the URL into proto. */
    snprintf(longurl, sizeof(longurl), "GET /%0249d?token=secretpw HTTP/1.1\r\nUser-Agent: NTRIP test\r\n\r\n", 0);
    failures += check(longurl, "rsp_ntripc: NTRIP request error: no HTTP/1.0 or HTTP/1.1\n");
    g_mrtk_ctx = NULL;
    mrtk_ctx_destroy(ctx);
    return failures != 0;
}
