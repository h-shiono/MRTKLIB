/* PPP loss of lock in epochs without a single point position (#852). */
#include <assert.h>
#include <stdio.h>

#include "mrtklib/mrtklib.h"
#include "mrtklib/rtklib.h"

static nav_t nav;
static rtk_t rtk;

int main(void) {
    prcopt_t opt = prcopt_default;
    obsd_t obs = {0};
    mrtk_ctx_t* ctx = mrtk_ctx_create();
    double* bias;

    assert(ctx);
    opt.mode = PMODE_PPP_KINEMA;
    opt.nf = 2;
    opt.ionoopt = IONOOPT_IFLC;
    opt.dynamics = 0;
    rtkinit(&rtk, &opt);
    obs.sat = obs.rcv = 1;
    obs.code[0] = CODE_L1C;
    obs.code[2] = CODE_L5Q;
    obs.L[0] = obs.L[2] = 1E8;
    rtk.ssat[0].iflc2 = 2;
    bias = &rtk.x[rtk.nx - MAXSAT]; /* first satellite, iono-free */
    *bias = 1.0;

    /* The second epoch of a backward pass already lacks a point position.
     * The flag on the fallback carrier is for the next interval we cross. */
    rtk.sol.time = gpst2time(2400, 1030.0);
    obs.time = gpst2time(2400, 1000.0);
    obs.LLI[2] = LLI_SLIP;
    assert(!rtkpos(ctx, &rtk, &obs, 1, &nav));
    assert(*bias == 1.0);

    /* An epoch without that phase must not consume the pending flag. */
    obs.time = timeadd(obs.time, -30.0);
    obs.LLI[2] = 0;
    obs.L[2] = 0.0;
    assert(!rtkpos(ctx, &rtk, &obs, 1, &nav));
    assert(*bias == 1.0);

    obs.time = timeadd(obs.time, -30.0);
    obs.L[2] = 1E8;
    assert(!rtkpos(ctx, &rtk, &obs, 1, &nav));
    assert(*bias == 0.0);

    /* Half-cycle ambiguity is current, even in a backward pass. */
    *bias = 1.0;
    obs.LLI[0] = LLI_HALFC;
    pppskip(&rtk, &obs, 1, &nav);
    assert(*bias == 0.0);
    *bias = 1.0;
    obs.LLI[0] = 0;
    pppskip(&rtk, &obs, 1, &nav);
    assert(*bias == 1.0);

    rtkfree(&rtk);
    mrtk_ctx_destroy(ctx);
    printf("%s: OK\n", __FILE__);
    return 0;
}
