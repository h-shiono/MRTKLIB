/* Test decodeftppath() and stropen() for FTP/HTTP paths without a password.
 * Includes mrtk_stream.c to reach the private decodeftppath() and ftp_t. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/stream/mrtk_stream.c"

static int check_decode(const char* path, const char* exp_addr, const char* exp_file, const char* exp_user,
                        const char* exp_passwd, int exp_t0) {
    char addr[MAXSTRPATH] = "X", file[MAXSTRPATH] = "X", user[MAXSTRPATH] = "X", passwd[MAXSTRPATH] = "X";
    int topts[4] = {-1, -1, -1, -1};
    int failed;

    decodeftppath(path, addr, file, user, passwd, topts);
    failed = strcmp(addr, exp_addr) != 0 || strcmp(file, exp_file) != 0 || strcmp(user, exp_user) != 0 ||
             strcmp(passwd, exp_passwd) != 0 || topts[0] != exp_t0;
    if (failed) fprintf(stderr, "Unexpected decode for %s\n", path);
    return failed;
}

static int check_stropen(int type, const char* path) {
    stream_t* s = calloc(1, sizeof(*s));
    const ftp_t* ftp;
    int failed;

    if (!s) exit(2);
    strinit(s);
    failed = stropen(s, type, STR_MODE_R, path) != 1 || s->state != 1 || !s->port;
    if (!failed) {
        ftp = (const ftp_t*)s->port;
        failed = strcmp(ftp->user, "anonymous") != 0 || strcmp(ftp->passwd, "") != 0 ||
                 strcmp(ftp->addr, "127.0.0.1") != 0 || strcmp(ftp->file, "pub/file.gz") != 0;
    }
    if (failed) fprintf(stderr, "Unexpected stropen(%d) for %s\n", type, path);
    strclose(s);
    free(s);
    return failed;
}

int main(void) {
    char addr[MAXSTRPATH], file[MAXSTRPATH];
    int failures = 0;

    /* Passwordless user@host previously dereferenced NULL at *q = '\0'. */
    failures += check_decode("anonymous@127.0.0.1/pub/file.gz", "127.0.0.1", "pub/file.gz", "anonymous", "", 0);
    failures += check_decode("anonymous@127.0.0.1", "127.0.0.1", "", "anonymous", "", 0);
    failures += check_decode("@127.0.0.1/file", "127.0.0.1", "file", "", "", 0);
    /* Existing user:passwd and no-credentials forms keep working. */
    failures += check_decode("user:secret@127.0.0.1/pub/file.gz::T=10,1800,60,300", "127.0.0.1", "pub/file.gz", "user",
                             "secret", 10);
    failures += check_decode("127.0.0.1/pub/file.gz", "127.0.0.1", "pub/file.gz", "", "", 0);
    /* Optional output pointers may be NULL. */
    decodeftppath("anonymous@127.0.0.1/pub/file.gz", addr, file, NULL, NULL, NULL);
    failures += strcmp(addr, "127.0.0.1") != 0 || strcmp(file, "pub/file.gz") != 0;
    /* Public stropen() entry point for both FTP and HTTP streams. */
    failures += check_stropen(STR_FTP, "anonymous@127.0.0.1/pub/file.gz");
    failures += check_stropen(STR_HTTP, "anonymous@127.0.0.1/pub/file.gz");
    return failures != 0;
}
