/*------------------------------------------------------------------------------
 * unit test : RTK server initialization (#698)
 *
 * rtksvrnew() leaves the calloc() block unwritten where the server state is
 * zero; rtksvrinit() takes memory of any content. Both must give the same
 * server. One server comes from rtksvrnew(), the other from rtksvrinit() on a
 * block filled with 0xA5:
 *   (1) both initialize
 *   (2) the two structs hold the same bytes, apart from the members that hold
 *       heap pointers or locks (rtk, stream[], lock, and the pointers inside
 *       nav and obs[][]) and solbuf[], copied from a stack struct whose padding
 *       is unspecified
 *   (3) those members hold the same state: filter size, solution buffer,
 *       ephemeris table sizes, allocated buffers
 *   (4) init_raw() and init_rtcm() set only part of raw_t and rtcm_t: the rest
 *       of the 0xA5 block is zero
 *-----------------------------------------------------------------------------*/
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrtklib/rtklib.h"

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

#define OFF(m) offsetof(rtksvr_t, m)

static int same(const rtksvr_t* a, const rtksvr_t* b, size_t from, size_t to) {
    return memcmp((const char*)a + from, (const char*)b + from, to - from) == 0;
}

static int all_zero(const void* p, size_t n) {
    const unsigned char* c = (const unsigned char*)p;
    size_t i;
    for (i = 0; i < n; i++) {
        if (c[i]) {
            return 0;
        }
    }
    return 1;
}

/* heap pointers of the server, taken out so that the structs can be compared */
typedef struct {
    eph_t* eph;
    geph_t* geph;
    seph_t* seph;
    obsd_t* data[3][MAXOBSBUF];
} ptrs_t;

static int take_ptrs(rtksvr_t* svr, ptrs_t* p) {
    int i, j, ok = svr->nav.eph && svr->nav.geph && svr->nav.seph;

    p->eph = svr->nav.eph;
    p->geph = svr->nav.geph;
    p->seph = svr->nav.seph;
    svr->nav.eph = NULL;
    svr->nav.geph = NULL;
    svr->nav.seph = NULL;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < MAXOBSBUF; j++) {
            ok = ok && svr->obs[i][j].data;
            p->data[i][j] = svr->obs[i][j].data;
            svr->obs[i][j].data = NULL;
        }
    }
    return ok;
}

static void put_ptrs(rtksvr_t* svr, const ptrs_t* p) {
    int i, j;

    svr->nav.eph = p->eph;
    svr->nav.geph = p->geph;
    svr->nav.seph = p->seph;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < MAXOBSBUF; j++) {
            svr->obs[i][j].data = p->data[i][j];
        }
    }
}

int main(void) {
    rtksvr_t* a = rtksvrnew();
    rtksvr_t* b = (rtksvr_t*)malloc(sizeof(rtksvr_t));
    ptrs_t* pa = (ptrs_t*)malloc(sizeof(ptrs_t));
    ptrs_t* pb = (ptrs_t*)malloc(sizeof(ptrs_t));
    int i, ok;

    if (!a || !b || !pa || !pb) {
        printf("FAIL: allocation\n");
        return 1;
    }
    memset(b, 0xA5, sizeof(rtksvr_t));
    CHECK(rtksvrinit(b) == 1, "(1) rtksvrinit() on a 0xA5 block");

    ok = take_ptrs(a, pa);
    ok = take_ptrs(b, pb) && ok;
    CHECK(ok, "(3) ephemeris tables and observation buffers allocated");

    CHECK(same(a, b, 0, OFF(rtk)), "(2) state .. nsol");
    CHECK(same(a, b, OFF(nb), OFF(solbuf)), "(2) nb .. pbuf");
    CHECK(same(a, b, OFF(nmsg), OFF(raw)), "(2) nmsg");
    CHECK(same(a, b, OFF(raw), OFF(rtcm)), "(2) raw[3]");
    CHECK(same(a, b, OFF(rtcm), OFF(sstat)), "(2) rtcm[3]");
    CHECK(same(a, b, OFF(sstat), OFF(obs)), "(2) sstat .. files");
    CHECK(same(a, b, OFF(obs), OFF(nav)), "(2) obs[3][MAXOBSBUF]");
    CHECK(same(a, b, OFF(nav), OFF(sbsmsg)), "(2) nav");
    CHECK(same(a, b, OFF(sbsmsg), OFF(stream)), "(2) sbsmsg");
    CHECK(same(a, b, OFF(moni), OFF(lock)), "(2) moni .. bl_reset");
    CHECK(same(a, b, OFF(ctx), sizeof(rtksvr_t)), "(2) ctx .. mdciono");

    CHECK(a->rtk.nx == b->rtk.nx && a->rtk.na == b->rtk.na && a->rtk.nx > 0 && b->rtk.x && b->rtk.P,
          "(3) rtk: same filter size, state allocated");
    for (i = 0, ok = 1; i < MAXSOLBUF; i++) {
        ok = ok && a->solbuf[i].stat == 0 && b->solbuf[i].stat == 0 && b->solbuf[i].time.time == 0 &&
             b->solbuf[i].ns == 0;
    }
    CHECK(ok, "(3) solbuf[] empty");
    for (i = 0, ok = 1; i < MAXSTRRTK; i++) {
        ok = ok && a->stream[i].type == b->stream[i].type && a->stream[i].state == b->stream[i].state &&
             !b->stream[i].port;
    }
    CHECK(ok, "(3) stream[]: same type and state, no port");
    CHECK(b->nav.n == MAXSAT * 4 && b->nav.ng == NSATGLO * 2 && b->nav.ns == NSATSBS * 2,
          "(3) nav: ephemeris table sizes");

    CHECK(all_zero(b->raw, sizeof(b->raw)) && all_zero(b->rtcm, sizeof(b->rtcm)), "(4) raw[3] and rtcm[3] all zero");
    CHECK(all_zero(&b->nav.stat, sizeof(b->nav.stat)) && all_zero(&b->sstat, sizeof(b->sstat)) &&
              all_zero(b->sbsmsg, sizeof(b->sbsmsg)),
          "(4) nav.stat, sstat and sbsmsg all zero");

    put_ptrs(a, pa);
    put_ptrs(b, pb);
    rtksvrfree(a);
    rtksvrfree(b);
    free(a);
    free(b);
    free(pa);
    free(pb);

    printf("%s: utest_rtksvr_init (%d failure%s)\n", fails ? "FAILED" : "PASSED", fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
}
