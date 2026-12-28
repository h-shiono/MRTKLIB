/*------------------------------------------------------------------------------
 * tests : event ring of the rtk receiver command layer (apps/rtkrcv)
 *
 * Coverage: publication order, sequence lookup, ring overflow, and copying
 * the newest solutions in order. Also checks validation of displayed values.
 *
 * Explicit CHECK macro (not assert) so it is robust under -DNDEBUG.
 *----------------------------------------------------------------------------*/
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "rcvevent.h"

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

static rcvevent_t out[16];

static uint64_t publish_log(rcvevent_ring_t* ring, const char* text) {
    rcvevent_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.kind = RCVEVENT_LOG;
    snprintf(ev.data.log.text, sizeof(ev.data.log.text), "%s", text);
    return rcvevent_publish(ring, &ev);
}

static uint64_t publish_solution(rcvevent_ring_t* ring, int week_sec, int stat) {
    rcvevent_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.kind = RCVEVENT_SOLUTION;
    ev.data.solution.sol.time.time = week_sec;
    ev.data.solution.sol.stat = (uint8_t)stat;
    ev.data.solution.rb[0] = 1.0;
    return rcvevent_publish(ring, &ev);
}

static void test_empty(void) {
    rcvevent_ring_t ring;

    printf("--- test_empty\n");
    CHECK(rcvevent_init(&ring, 4), "init");
    CHECK(rcvevent_oldest(&ring) == 0, "empty: oldest 0");
    CHECK(rcvevent_get(&ring, 0) == NULL && rcvevent_get(&ring, 1) == NULL, "empty: no entries");
    rcvevent_free(&ring);
}

static void test_publish(void) {
    rcvevent_ring_t ring;
    const rcvevent_t* ev;
    char message[RCVEVENT_TEXT];

    CHECK(rcvevent_init(&ring, 4), "init");
    memset(message, 'a', sizeof(message) - 1);
    message[sizeof(message) - 1] = '\0';
    CHECK(
        publish_log(&ring, message) == 1 && publish_solution(&ring, 100, SOLQ_FIX) == 2 && publish_log(&ring, "c") == 3,
        "seq starts at 1 and increases across kinds");
    ev = rcvevent_get(&ring, 1);
    CHECK(ev && ev->seq == 1 && ev->kind == RCVEVENT_LOG && strcmp(ev->data.log.text, message) == 0,
          "full log payload copied");
    ev = rcvevent_get(&ring, 2);
    CHECK(ev && ev->seq == 2 && ev->kind == RCVEVENT_SOLUTION && ev->data.solution.sol.time.time == 100 &&
              ev->data.solution.sol.stat == SOLQ_FIX && ev->data.solution.rb[0] == 1.0,
          "solution payload copied");
    rcvevent_free(&ring);
}

static void test_overflow(void) {
    rcvevent_ring_t ring;
    const rcvevent_t* ev;
    char text[8];
    int i;

    printf("--- test_overflow\n");
    rcvevent_init(&ring, 4);
    for (i = 1; i <= 10; i++) {
        snprintf(text, sizeof(text), "%d", i);
        publish_log(&ring, text);
    }
    CHECK(ring.last == 10 && rcvevent_oldest(&ring) == 7, "10 into 4: oldest 7");
    CHECK(rcvevent_get(&ring, 6) == NULL && rcvevent_get(&ring, 11) == NULL, "get: dropped and future seq absent");
    ev = rcvevent_get(&ring, 7);
    CHECK(ev && ev->seq == 7 && strcmp(ev->data.log.text, "7") == 0, "get: oldest held entry");
    rcvevent_free(&ring);
}

static void test_read_newest(void) {
    rcvevent_ring_t ring;
    uint64_t next;
    int i, n;

    printf("--- test_read_newest\n");
    rcvevent_init(&ring, 8);
    n = rcvevent_read_newest(&ring, 0, RCVEVENT_SOLUTION, out, 2, &next);
    CHECK(n == 0 && next == 0, "empty: nothing, next 0");
    /* seq 1..12: odd = solution (time = seq), even = log; 5..12 held */
    for (i = 1; i <= 12; i++) {
        if (i % 2) {
            publish_solution(&ring, i, SOLQ_FLOAT);
        } else {
            publish_log(&ring, "x");
        }
    }
    n = rcvevent_read_newest(&ring, 0, RCVEVENT_SOLUTION, out, 2, &next);
    CHECK(n == 2 && out[0].seq == 9 && out[1].seq == 11 && next == 12, "newest 2 solutions, oldest first");
    n = rcvevent_read_newest(&ring, 0, RCVEVENT_SOLUTION, out, 8, &next);
    CHECK(n == 4 && out[0].seq == 5 && out[3].seq == 11, "dropped events skipped: held solutions 5..11");
    n = rcvevent_read_newest(&ring, 9, RCVEVENT_SOLUTION, out, 8, &next);
    CHECK(n == 1 && out[0].seq == 11 && out[0].data.solution.sol.time.time == 11, "after 9: only 11");
    n = rcvevent_read_newest(&ring, 11, RCVEVENT_SOLUTION, out, 8, &next);
    CHECK(n == 0 && next == 12, "after 11: none, cursor moves to last");
    n = rcvevent_read_newest(&ring, 12, RCVEVENT_SOLUTION, out, 8, &next);
    CHECK(n == 0 && next == 12, "after last: none");
    n = rcvevent_read_newest(&ring, 0, RCVEVENT_STATUS, out, 8, &next);
    CHECK(n == 0, "no event of the kind");
    rcvevent_free(&ring);
}

static void test_solution_finite(void) {
    rcvevent_solution_t solution = {0};
    CHECK(rcvevent_solution_finite(&solution), "finite solution");
    solution.sol.rr[3] = NAN;
    solution.sol.qv[0] = NAN;
    solution.sol.dtr[0] = INFINITY;
    CHECK(rcvevent_solution_finite(&solution), "display does not use velocity or clock bias");
    solution.sol.time.sec = NAN;
    CHECK(!rcvevent_solution_finite(&solution), "non-finite time rejected");
    solution.sol.time.sec = 0.5;
    solution.sol.qr[5] = INFINITY;
    CHECK(!rcvevent_solution_finite(&solution), "non-finite covariance rejected");
    solution.sol.qr[5] = 0.0f;
    solution.rb[1] = NAN;
    CHECK(!rcvevent_solution_finite(&solution), "non-finite base rejected");
    solution.rb[1] = 0.0;
    solution.separation = NAN;
    solution.has_separation = 1;
    CHECK(!rcvevent_solution_finite(&solution), "non-finite separation rejected");
}

int main(void) {
    test_empty();
    test_solution_finite();
    test_publish();
    test_overflow();
    test_read_newest();
    printf("%s (%d failure%s)\n", fails ? "FAILED" : "PASSED", fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
}
