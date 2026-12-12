/*------------------------------------------------------------------------------
 * Coverage: lifecycle results and event boundaries, notice and trace output,
 * independent solver-message reads, and the collector drain at stop.
 *
 * One process runs the cases in order because sysopts permits one instance.
 *----------------------------------------------------------------------------*/
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_context.h"
#include "mrtklib/mrtk_coords.h"
#include "mrtklib/mrtk_geoid.h"
#include "mrtklib/mrtk_sys.h"
#include "mrtklib/mrtk_trace.h"
#include "rcvcmd.h"

static int fails;
static rcvcmd_solution_t solutions;
static rcvcmd_error_t errors;
static rcvcmd_io_t io;
static int start_command_notices, stop_command_notices;
static const char start_hook[] = "exit 3 # start-secret";
static const char stop_hook[] = "kill -9 $$ # stop-secret";
static int start_hook_status, stop_hook_status;

#define CHECK(cond, msg)                          \
    do {                                          \
        if (!(cond)) {                            \
            fprintf(stderr, "FAIL: %s\n", (msg)); \
            fails++;                              \
        }                                         \
    } while (0)

#ifdef RCVCMD_TEST_THREADS
#include <errno.h>

static int fail_thread_create, collector_joinable, collector_joined, create_calls, join_calls, inject_at_stop;
static pthread_t collector_thread;
int __real_pthread_create(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
int __real_pthread_join(pthread_t, void**);
void __real_rtksvrstop(rtksvr_t*, char**);

int __wrap_pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*run)(void*), void* arg) {
    int result;
    create_calls++;
    if (fail_thread_create) return EAGAIN;
    result = __real_pthread_create(thread, attr, run, arg);
    if (!result && !collector_joinable) {
        collector_thread = *thread;
        collector_joinable = 1;
    }
    return result;
}

int __wrap_pthread_join(pthread_t thread, void** result) {
    /* A successful join ends the lifetime of the thread ID. */
    int is_collector = collector_joinable && pthread_equal(thread, collector_thread);
    join_calls++;
    int status = __real_pthread_join(thread, result);
    if (is_collector) {
        CHECK(status == 0, "collector join succeeds");
        if (!status) {
            collector_joinable = 0;
            collector_joined++;
        }
    }
    return status;
}

void __wrap_rtksvrstop(rtksvr_t* svr, char** commands) {
    __real_rtksvrstop(svr, commands);
    if (!inject_at_stop) return;

    /* Feed the final drain after the positioning thread has joined. */
    rtksvrlock(svr);
    memset(svr->rtk.errbuf, 'x', sizeof(svr->rtk.errbuf));
    /* A formatted solver message includes the newline before its NUL. */
    for (int i = RCVEVENT_TEXT - 2; i < MAXERRMSG; i += RCVEVENT_TEXT - 1) {
        svr->rtk.errbuf[i] = '\n';
    }
    svr->rtk.errbuf[MAXERRMSG - 1] = '\n';
    svr->rtk.neb = MAXERRMSG;
    svr->solbuf[0] = (sol_t){.time = {1724324400, 0.5}, .rr = {-3961904.9, 3310130.0, 3741500.0}, .stat = SOLQ_SINGLE};
    svr->solbuf[1] = svr->solbuf[0];
    svr->solbuf[1].time.sec = NAN;
    svr->solbuf[2] = svr->solbuf[0];
    svr->solbuf[2].qr[0] = INFINITY;
    svr->nsol = 3;
    rtksvrunlock(svr);
}

static int resource_case(const char* name) {
    rcvcmd_t* cmd;
    int close_first = !strcmp(name, "close_without_initialize");
    int failure = !strcmp(name, "collector_create_failure");
    if (!close_first && !failure && strcmp(name, "destroy_without_initialize")) return 1;
    if (failure) {
        fail_thread_create = 1;
        CHECK(rcvcmd_create() == NULL, "collector creation failure rejects command instance");
        CHECK(!collector_joinable && !join_calls, "failed thread creation has no thread to join");
        CHECK(create_calls == 1, "failed creation attempts one collector thread");
        fail_thread_create = 0;
    }
    cmd = rcvcmd_create();
    CHECK(cmd != NULL && collector_joinable, "collector starts at create, including after a failed create");
    CHECK(create_calls == 1 + failure, "only the collector creates a thread");
    if (!cmd) return 1;
    if (close_first) {
        rcvcmd_close(cmd);
        CHECK(collector_joined == 1, "close without initialize joins collector");
        rcvcmd_close(cmd);
        CHECK(join_calls == 1, "repeated close joins only once");
    }
    rcvcmd_destroy(cmd);
    CHECK(join_calls == 1 && collector_joined == 1, "collector joined exactly once without initialize");
    printf("%s: %s (%d failures)\n", name, fails ? "FAILED" : "PASSED", fails);
    return fails ? 1 : 0;
}
#endif

static void on_notice(void* arg, const rcvcmd_notice_t* value) {
    rcvcmd_t* cmd = (rcvcmd_t*)arg;
    rcvcmd_result_t result;
    if (value->code == RCVCMD_NOTICE_START_COMMAND_ERROR) {
        start_command_notices++;
        CHECK(strcmp(value->text, start_hook) == 0 && value->status == start_hook_status,
              "start notice retains the command text and system return value");
    } else if (value->code == RCVCMD_NOTICE_STOP_COMMAND_ERROR) {
        stop_command_notices++;
        CHECK(strcmp(value->text, stop_hook) == 0 && value->status == stop_hook_status,
              "stop notice retains the command text and system return value");
    }
    /* Reentrant read proves that notices run outside the publish mutex. */
    uint64_t boundary = rcvcmd_last_seq(cmd);
    result = rcvcmd_start(cmd, &io);
    CHECK(result.kind == (rcvcmd_shutdown_requested(cmd) ? RCVCMD_SHUTTING_DOWN : RCVCMD_BUSY) &&
              result.seq == boundary && rcvcmd_last_seq(cmd) == boundary,
          "refused request during notice publishes nothing");
}

static int overwrite(void* arg, const char* path) {
    (void)arg;
    (void)path;
    return 1;
}

static void set_option(rcvcmd_t* cmd, const char* name, const char* value) {
    rcvcmd_option_t option;
    int found = rcvcmd_find_option(cmd, name, &option);
    CHECK(found, "option exists");
    if (found) CHECK(rcvcmd_set_option(cmd, &option, value) == RCVCMD_CONFIG_SUCCESS, "set option");
}

static void destroy_context(rcvcmd_t* cmd, mrtk_ctx_t* ctx) {
    rcvcmd_close(cmd);
    g_mrtk_ctx = NULL;
    mrtk_ctx_destroy(ctx);
    rcvcmd_destroy(cmd);
}

static void quiet_notice(void* arg, const rcvcmd_notice_t* value) {
    (void)arg;
    (void)value;
}

static void read_trace(const char* path, char* text, size_t size) {
    FILE* fp = fopen(path, "r");
    CHECK(fp != NULL, "read trace file");
    text[0] = '\0';
    if (!fp) return;
    text[fread(text, 1, size - 1, fp)] = '\0';
    CHECK(feof(fp), "trace file fits test buffer");
    fclose(fp);
    CHECK(unlink(path) == 0, "remove trace file");
}

static int count_text(const char* text, const char* needle) {
    int count = 0;
    while ((text = strstr(text, needle))) {
        count++;
        text += strlen(needle);
    }
    return count;
}

static void notice_checks(char* config) {
    mrtk_ctx_t* ctx = mrtk_ctx_create();
    rcvcmd_t* cmd;
    const rcvcmd_io_t output = {NULL, quiet_notice, overwrite};
    gtime_t rst = {0};
    FILE* fp;
    char text[32768], expected[96];
    CHECK(ctx != NULL, "notice test context created");
    if (!ctx) return;
    g_mrtk_ctx = ctx;
    cmd = rcvcmd_create();
    CHECK(cmd != NULL, "notice test instance created");
    if (!cmd) {
        g_mrtk_ctx = NULL;
        mrtk_ctx_destroy(ctx);
        return;
    }
    rcvcmd_initialize(cmd, config, "admin", "", 0, 0, rst);
    set_option(cmd, "misc-startcmd", "");
    set_option(cmd, "misc-stopcmd", "");
    traceopen(ctx, "notices.trace");
    tracelevel(ctx, 2);

    set_option(cmd, "pos1-correction", "bds-b2b");
    CHECK(rcvcmd_start(cmd, &output).kind == RCVCMD_START_FAILED, "correction fixture fails");
    /* A TCP client without a port fails before connecting. */
    set_option(cmd, "pos1-correction", "none");
    set_option(cmd, "inpstr1-type", "tcpcli");
    set_option(cmd, "inpstr1-path", "user:stream-secret@localhost");
    CHECK(rcvcmd_start(cmd, &output).kind == RCVCMD_START_FAILED, "stream password fixture fails");
    set_option(cmd, "inpstr1-type", "file");
    set_option(cmd, "inpstr1-path", "user:sensitive@part@missing/observations");
    CHECK(rcvcmd_start(cmd, &output).kind == RCVCMD_START_FAILED, "file fixture fails");
    set_option(cmd, "inpstr1-type", "off");
    set_option(cmd, "inpstr1-path", "");

    fp = fopen("empty.atx", "w");
    CHECK(fp != NULL, "create empty antenna fixture");
    if (fp) fclose(fp);
    set_option(cmd, "file-cmdfile1", "missing.cmd");
    set_option(cmd, "file-rcvantfile", "empty.atx");
    set_option(cmd, "file-satantfile", "missing-satellite.atx");
    set_option(cmd, "ant1-anttype", "MISSING-ANTENNA");
    set_option(cmd, "out-geoid", "gsi2000");
    set_option(cmd, "file-geoidfile", "missing-geoid.dat");
    CHECK(rcvcmd_start(cmd, &output).kind == RCVCMD_SUCCESS, "notice fixture server starts");
    rcvcmd_stop(cmd, &output);
    set_option(cmd, "file-cmdfile1", "");
    set_option(cmd, "file-rcvantfile", "missing-receiver.atx");
    set_option(cmd, "file-satantfile", "empty.atx");
    set_option(cmd, "out-geoid", "internal");
    set_option(cmd, "file-geoidfile", "");
    CHECK(rcvcmd_start(cmd, &output).kind == RCVCMD_SUCCESS, "receiver antenna failure is nonfatal");
    rcvcmd_stop(cmd, &output);
    set_option(cmd, "file-rcvantfile", "");
    set_option(cmd, "file-satantfile", "");
    set_option(cmd, "ant1-anttype", "");
    CHECK(unlink("empty.atx") == 0, "remove antenna fixture");

    traceclose(ctx);
    read_trace("notices.trace", text, sizeof(text));
    CHECK(count_text(text, "startsvr: ") == 1, "correction failure logs once");
    CHECK(count_text(text, "rtk server start error (str1 open error)\n") == 2 && !strstr(text, "stream-secret"),
          "level 2 omits stream paths");
    CHECK(count_text(text, "geoid data open error: missing-geoid.dat") == 1, "geoid notice logs once");

    for (int level = 2; level <= 3; level++) {
        traceopen(ctx, "commands.trace");
        tracelevel(ctx, level);
        set_option(cmd, "inpstr1-type", "tcpcli");
        set_option(cmd, "inpstr1-path", "user:stream-secret@localhost");
        CHECK(rcvcmd_start(cmd, &output).kind == RCVCMD_START_FAILED, "stream password fixture fails");
        set_option(cmd, "inpstr1-type", "off");
        set_option(cmd, "inpstr1-path", "");
        set_option(cmd, "misc-startcmd", start_hook);
        set_option(cmd, "misc-stopcmd", stop_hook);
        CHECK(rcvcmd_start(cmd, &output).kind == RCVCMD_SUCCESS, "server starts despite hook failure");
        CHECK(rcvcmd_stop(cmd, &output).kind == RCVCMD_SUCCESS, "server stops despite hook failure");
        set_option(cmd, "misc-startcmd", ": # start-success");
        set_option(cmd, "misc-stopcmd", ": # stop-success");
        CHECK(rcvcmd_start(cmd, &output).kind == RCVCMD_SUCCESS, "server starts with successful hook");
        CHECK(rcvcmd_stop(cmd, &output).kind == RCVCMD_SUCCESS, "server stops with successful hook");
        set_option(cmd, "misc-startcmd", "");
        set_option(cmd, "misc-stopcmd", "");
        traceclose(ctx);
        read_trace("commands.trace", text, sizeof(text));
        snprintf(expected, sizeof(expected), "start command exec error (%d)\n", start_hook_status);
        CHECK(count_text(text, expected) == 1, "failing start hook logs its status at level 2");
        snprintf(expected, sizeof(expected), "stop command exec error (%d)\n", stop_hook_status);
        CHECK(count_text(text, expected) == 1, "failing stop hook logs its status at level 2");
        CHECK(!strstr(text, "start-success") && !strstr(text, "stop-success"), "successful hooks are not logged");
        if (level == 2) {
            CHECK(!strstr(text, "start-secret") && !strstr(text, "stop-secret") && !strstr(text, "stream-secret"),
                  "level 2 omits hook commands and stream paths");
        } else {
            snprintf(expected, sizeof(expected), "start command exec error: %s (%d)\n", start_hook, start_hook_status);
            CHECK(count_text(text, expected) == 1, "level 3 names the failing start hook");
            snprintf(expected, sizeof(expected), "stop command exec error: %s (%d)\n", stop_hook, stop_hook_status);
            CHECK(count_text(text, expected) == 1, "level 3 names the failing stop hook");
            CHECK(count_text(text, "rtk server start error (str1 open error path=user:stream-secret@localhost)") == 1,
                  "level 3 keeps the stream path");
        }
    }
    destroy_context(cmd, ctx);
}

static void replay_notice(void* arg, const rcvcmd_notice_t* value) {
    (void)arg;
    CHECK(value->code == RCVCMD_NOTICE_SERVER_STOPPED, "replay has no error notices");
}

static void errbuf_checks(rcvcmd_t* cmd, const char* path) {
    rcvcmd_io_t output = {0};
    char stream[1024];
    rcvcmd_error_t other_errors;
    uint64_t after, cursor, other;
    uint32_t started;
    int saw_message = 0;
    snprintf(stream, sizeof(stream), "%s::T::x10", path);
    CHECK(access(path, R_OK) == 0, "MALIB fixture is readable");
    set_option(cmd, "inpstr1-type", "file");
    set_option(cmd, "inpstr1-path", stream);
    set_option(cmd, "inpstr1-format", "sbf");
    set_option(cmd, "pos1-posmode", "kinematic");
    set_option(cmd, "pos1-correction", "none");
    set_option(cmd, "pos1-sateph", "brdc");
    set_option(cmd, "out-outsingle", "on");
    output.arg = cmd;
    output.notice = replay_notice;
    output.confirm_overwrite = overwrite;
    after = cursor = rcvcmd_last_seq(cmd);
    CHECK(rcvcmd_start(cmd, &output).kind == RCVCMD_SUCCESS, "MALIB replay starts");
    started = tickget();
    do {
        sleepms(50);
        rcvcmd_read_errors(cmd, &cursor, &errors);
    } while (!strstr(errors.errbuf, "no base station observation data for rtk") && tickget() - started < 15000);
    CHECK(strstr(errors.errbuf, "no base station observation data for rtk"),
          "real missing-base errors arrive within 15 seconds");
    CHECK(rcvcmd_stop(cmd, &output).kind == RCVCMD_SUCCESS, "MALIB replay stops and drains errors");

    cursor = other = after;
    do {
        int n = rcvcmd_read_errors(cmd, &cursor, &errors);
        CHECK(rcvcmd_read_errors(cmd, &other, &other_errors) == n && other == cursor &&
                  !strcmp(errors.errbuf, other_errors.errbuf),
              "both readers receive the same solver messages");
        if (n) saw_message = 1;
    } while (errors.n);
    CHECK(saw_message && cursor == rcvcmd_last_seq(cmd),
          "both readers read solver messages through the event boundary");
}

#ifdef RCVCMD_TEST_THREADS
static void collector_bounds(rcvcmd_t* cmd, mrtk_ctx_t* ctx) {
    rcvcmd_io_t output = {cmd, quiet_notice, overwrite};
    uint64_t before, cursor;
    const rcvevent_solution_t* solution;
    char text[1024];
    double pos[3];
    set_option(cmd, "out-height", "geodetic");
    set_option(cmd, "out-geoid", "egm96");
    set_option(cmd, "file-geoidfile", "missing-geoid.dat");
    /* Before start: the server threads read the trace level. */
    traceopen(ctx, "invalid-solution.trace");
    tracelevel(ctx, 1);
    CHECK(rcvcmd_start(cmd, &output).kind == RCVCMD_SUCCESS, "missing geoid file does not prevent start");
    before = rcvcmd_last_seq(cmd);

    inject_at_stop = 1;
    CHECK(rcvcmd_stop(cmd, &output).kind == RCVCMD_SUCCESS, "stop drains buffered errors and solutions");
    inject_at_stop = 0;
    cursor = before;
    CHECK(rcvcmd_read_errors(cmd, &cursor, &errors) == MAXERRMSG && errors.errbuf[MAXERRMSG] == '\0',
          "full solver buffer leaves room for the console terminator");
    cursor = before;
    CHECK(rcvcmd_read_solutions(cmd, &cursor, &solutions) == 1, "only the finite solution reaches the console");
    traceclose(ctx);
    read_trace("invalid-solution.trace", text, sizeof(text));
    CHECK(count_text(text, "non-finite values") == 1, "one diagnostic for consecutive invalid solutions");
    if (!solutions.nsol) return;
    solution = &solutions.events[0].data.solution;
    ecef2pos(solution->sol.rr, pos);
    CHECK(solution->height_type == 1 && solution->geoid_model == GEOID_EMBEDDED && solution->has_separation &&
              solution->separation == geoidh(pos),
          "solution records the internal geoid and its separation when the configured file is missing");
}
#endif

int main(int argc, char** argv) {
    char directory[] = "utest_rcvcmd_events_XXXXXX";
    char config[1024] = "events.conf";
    char* original = getcwd(NULL, 0);
    FILE* fp;
    rcvcmd_t* cmd;
    mrtk_ctx_t* ctx;
    rcvcmd_result_t result;
    rcvcmd_option_t input_path;
    uint64_t cursor, other, last;
    gtime_t rst = {0};
    double geoid_pos[2] = {30.0 * D2R, 0.0}, embedded_height;
    int bounds = 0;

#ifdef RCVCMD_TEST_THREADS
    bounds = argc == 2 && !strcmp(argv[1], "collector_bounds");
    if (argc == 2 && !bounds) {
        free(original);
        return resource_case(argv[1]);
    }
#endif
    if (!bounds && argc != 1 && (argc != 3 || strcmp(argv[1], "errbuf"))) return 1;
    if (!original || !mkdtemp(directory) || chdir(directory)) return 1;
    fp = fopen(config, "w");
    if (!fp) return 1;
    fputs(
        "inpstr1-type = off\ninpstr2-type = off\ninpstr3-type = off\n"
        "outstr1-type = off\noutstr2-type = off\n"
        "logstr1-type = off\nlogstr2-type = off\nlogstr3-type = off\n"
        "pos1-posmode = single\n",
        fp);
    if (fclose(fp)) return 1;
    ctx = mrtk_ctx_create();
    if (!ctx) return 1;
    g_mrtk_ctx = ctx;
    cmd = rcvcmd_create();
    if (!cmd) return 1;
    CHECK(rcvcmd_create() == NULL, "second instance refused");
    CHECK(rcvcmd_last_seq(cmd) == 0, "empty boundary at create");
    rcvcmd_initialize(cmd, config, "admin", "", 0, 0, rst);
#ifdef RCVCMD_TEST_THREADS
    if (bounds) {
        collector_bounds(cmd, ctx);
        destroy_context(cmd, ctx);
        goto cleanup_files;
    }
#endif
    if (argc == 3) {
        errbuf_checks(cmd, argv[2]);
        destroy_context(cmd, ctx);
        goto cleanup_files;
    }
    start_hook_status = system(start_hook);
    stop_hook_status = system(stop_hook);
    CHECK(start_hook_status != 0 && stop_hook_status != 0, "hook fixtures fail");
    io.arg = cmd;
    io.notice = on_notice;
    io.confirm_overwrite = overwrite;

    result = rcvcmd_start(cmd, &io);
    CHECK(result.kind == RCVCMD_SUCCESS && result.state == RCVCMD_RUNNING && result.seq == 1,
          "start result carries claim seq");
    CHECK(rcvcmd_last_seq(cmd) == 2, "start publishes starting and running");
    result = rcvcmd_start(cmd, &io);
    CHECK(result.kind == RCVCMD_ALREADY_RUNNING && result.seq == 2 && rcvcmd_last_seq(cmd) == 2,
          "already running publishes nothing");
    sleepms(1600);
    CHECK(rcvcmd_last_seq(cmd) == 2, "time-less NONE solutions are skipped after collection");
    cursor = other = 0;
    CHECK(rcvcmd_read_solutions(cmd, &cursor, &solutions) == 0 && cursor == 2, "solution cursor advances over status");
    CHECK(rcvcmd_read_solutions(cmd, &other, &solutions) == 0 && other == cursor, "independent solution cursor");
    cursor = 0;
    CHECK(rcvcmd_read_errors(cmd, &cursor, &errors) == 0 && cursor == 2 && errors.errbuf[0] == '\0',
          "error cursor advances over status");

    result = rcvcmd_restart(cmd, &io);
    CHECK(result.kind == RCVCMD_SUCCESS && result.seq == 3, "restart claim seq");
    CHECK(rcvcmd_last_seq(cmd) == 6, "restart publishes four states");
    result = rcvcmd_stop(cmd, &io);
    CHECK(result.kind == RCVCMD_SUCCESS && result.seq == 7, "stop claim seq");
    CHECK(rcvcmd_last_seq(cmd) == 8, "stop publishes stopping and stopped");
    result = rcvcmd_stop(cmd, &io);
    CHECK(result.kind == RCVCMD_SUCCESS && result.seq == 8 && rcvcmd_last_seq(cmd) == 8,
          "second stop publishes nothing");

    set_option(cmd, "pos1-correction", "bds-b2b");
    result = rcvcmd_start(cmd, &io);
    CHECK(result.kind == RCVCMD_START_FAILED && result.seq == 9, "failed start returns claim seq");
    CHECK(rcvcmd_last_seq(cmd) == 10, "failed start publishes only two states");
    cursor = 8;
    CHECK(rcvcmd_read_errors(cmd, &cursor, &errors) == 0 && cursor == 10,
          "start notices do not become solver messages");

    /* Fail after the geoid opens, then verify the cleanup. */
    set_option(cmd, "pos1-correction", "none");
    set_option(cmd, "inpstr1-type", "file");
    set_option(cmd, "inpstr1-path", "missing/observations");
    embedded_height = geoidh(geoid_pos);
    CHECK(embedded_height != 0.0, "embedded geoid probe is nonzero");
    fp = fopen("empty-geoid.dat", "w");
    if (!fp) return 1;
    if (fclose(fp)) return 1;
    /* GSI rejects this position before reading the empty file. */
    CHECK(opengeoid(GEOID_GSI2000_M15, "empty-geoid.dat") && geoidh(geoid_pos) == 0.0,
          "empty GSI file gives a safe, distinct model probe");
    closegeoid();
    set_option(cmd, "out-geoid", "gsi2000");
    set_option(cmd, "file-geoidfile", "empty-geoid.dat");
    result = rcvcmd_start(cmd, &io);
    CHECK(result.kind == RCVCMD_START_FAILED && result.seq == 11, "stream failure claim seq");
    rcvcmd_lock_options(cmd);
    CHECK(rcvcmd_find_option(cmd, "inpstr1-path", &input_path) &&
              rcvcmd_option_modified(cmd, input_path.system, input_path.index),
          "a failed stream open retains the staged option mark");
    rcvcmd_unlock_options(cmd);
    CHECK(geoidh(geoid_pos) == embedded_height, "failed server start restores embedded geoid");
    CHECK(rcvcmd_last_seq(cmd) == 12, "stream failure publishes only two states");
    set_option(cmd, "out-geoid", "internal");
    set_option(cmd, "file-geoidfile", "");
    CHECK(unlink("empty-geoid.dat") == 0, "temporary geoid probe cleanup");
    set_option(cmd, "inpstr1-type", "off");
    set_option(cmd, "misc-startcmd", start_hook);
    set_option(cmd, "misc-stopcmd", stop_hook);
    result = rcvcmd_start(cmd, &io);
    CHECK(result.kind == RCVCMD_SUCCESS && result.state == RCVCMD_RUNNING && result.seq == 13,
          "recover after start failure despite failed start command");
    CHECK(rcvcmd_last_seq(cmd) == 14 && start_command_notices == 1,
          "recovery replies with the start command notice without publishing a solver message");
    result = rcvcmd_stop(cmd, &io);
    CHECK(result.kind == RCVCMD_SUCCESS && result.state == RCVCMD_STOPPED && result.seq == 15,
          "stop succeeds despite signaled stop command");
    CHECK(rcvcmd_last_seq(cmd) == 16 && stop_command_notices == 1,
          "stop replies with the stop command notice without publishing a solver message");
    set_option(cmd, "misc-startcmd", "");
    set_option(cmd, "misc-stopcmd", "");
    result = rcvcmd_start(cmd, &io);
    CHECK(result.kind == RCVCMD_SUCCESS && result.seq == 17 && rcvcmd_last_seq(cmd) == 18,
          "start again with external commands cleared");
    rcvcmd_request_shutdown(cmd);
    last = rcvcmd_last_seq(cmd);
    result = rcvcmd_restart(cmd, &io);
    CHECK(result.kind == RCVCMD_SHUTTING_DOWN && result.seq == last && rcvcmd_last_seq(cmd) == last,
          "shutdown refusal publishes nothing");
    rcvcmd_shutdown(cmd, &io);
    CHECK(rcvcmd_last_seq(cmd) == 20, "shutdown uses stop events");
    rcvcmd_close(cmd);
    rcvcmd_close(cmd);
    g_mrtk_ctx = NULL;
    mrtk_ctx_destroy(ctx);
    rcvcmd_destroy(cmd);
#ifdef RCVCMD_TEST_THREADS
    CHECK(collector_joined == 1, "initialized collector joins exactly once");
#endif
    notice_checks(config);
cleanup_files:
    CHECK(unlink(config) == 0 && chdir(original) == 0 && rmdir(directory) == 0, "temporary config cleanup");
    free(original);
    printf("%s (%d failures)\n", fails ? "FAILED" : "PASSED", fails);
    return fails ? 1 : 0;
}
