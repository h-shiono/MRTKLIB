/*------------------------------------------------------------------------------
 * sim.h : internal definitions of the `mrtk sim` observation simulator
 *
 * Copyright (C) 2026, MRTKLIB Contributors, All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * description : Types and functions shared by the sources of `mrtk sim`. The
 *               interface the simulator is built to is specified in
 *               docs/reference/sim-input.md (configuration and inputs) and
 *               docs/reference/sim-truth.md (conventions and outputs).
 *
 *-----------------------------------------------------------------------------*/
#ifndef MRTK_SIM_H
#define MRTK_SIM_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "mrtklib/mrtk_eph.h"
#include "mrtklib/mrtk_foundation.h"
#include "mrtklib/mrtk_nav.h"
#include "mrtklib/mrtk_time.h"

#define SIM_SPEC_INPUT "sim-input-v0" /* identifier of the input specification */
#define SIM_SPEC_TRUTH "sim-truth-v0" /* identifier of the truth specification */
#define SIM_SPEC_VERSION "0.5"        /* version of the specifications that this program follows */

#define SIM_MAXPATH 1024    /* max length of a file path, terminator included */
#define SIM_MAXFILE 16      /* max number of files of one orbit/clock key */
#define SIM_MAXSIG NFREQ    /* max number of signals: one observation slot each */
#define SIM_MAXNAME 32      /* max length of a station name, terminator included */
#define SIM_MAXLABEL 64     /* max length of a free-form station label, terminator included */
#define SIM_MAXSCENARIO 256 /* max length of the scenario label, terminator included */
#define SIM_MAXINPUT \
    (1 + 3 * SIM_MAXFILE + SIM_NCOMP) /* max number of input files: stations, nav, sp3, clk, external */

/* range of the integer ambiguity of an arc (cycles): wide enough that two arcs
   rarely share a value, small enough that the phase stays close to the code */
#define SIM_AMB_MAX 1000

/* range of a slip whose size a schedule leaves open (`random`), and the largest
   size of a slip of a schedule and of the builtin model (cycles) */
#define SIM_SLIP_RANDOM 100
#define SIM_SLIP_MAX 1000000
#define SIM_SLIP_MAX_BUILTIN 10000

/* orbit and clock modes (sim-truth.md section 4) */
enum { SIM_ORB_FINAL = 0, SIM_ORB_NONE };

/* tropospheric mapping functions (`conventions.tropo_mapping`) */
enum { SIM_MAPF_GMF = 0, SIM_MAPF_NMF };

/* interpolation of an external series (sim-input.md section 2.1) */
enum { SIM_INTERP_HOLD = 0, SIM_INTERP_LINEAR, SIM_INTERP_CUBIC };

/* component sources */
enum { SIM_SRC_NONE = 0, SIM_SRC_BUILTIN, SIM_SRC_EXTERNAL };

/* components, in the order the truth manifest lists them */
enum {
    SIM_COMP_SAT_CODE_BIAS = 0,
    SIM_COMP_SAT_PHASE_BIAS,
    SIM_COMP_RCV_CLOCK,
    SIM_COMP_RCV_CODE_BIAS,
    SIM_COMP_RCV_PHASE_BIAS,
    SIM_COMP_IONOSPHERE,
    SIM_COMP_TROPOSPHERE,
    SIM_COMP_MULTIPATH,
    SIM_COMP_NOISE,
    SIM_COMP_SLIPS,
    SIM_COMP_OUTAGES,
    SIM_NCOMP
};

/* tables whose rate `output.table_rates_s` sets */
enum { SIM_RATE_SAT_ORBIT_CLOCK = 0, SIM_RATE_SAT_BIAS, SIM_RATE_RCV_BIAS, SIM_RATE_TROPO, SIM_RATE_IONO, SIM_NRATE };

/* how an arc starts or ends (sim-truth.md section 5.2) */
enum {
    SIM_ARC_START = 0,
    SIM_ARC_RISE,
    SIM_ARC_SET,
    SIM_ARC_NO_ORBIT_CLOCK,
    SIM_ARC_SLIP,
    SIM_ARC_OUTAGE,
    SIM_ARC_RECEIVER_RESET,
    SIM_ARC_END
};

/* kinds of outages (sim-input.md section 3.2) */
enum { SIM_OUT_MAINTENANCE = 0, SIM_OUT_RECEIVER_RESET, SIM_OUT_DATA_GAP, SIM_NOUT };

/* truth tables, in the order the manifest lists them */
enum {
    SIM_TAB_STATIONS = 0,
    SIM_TAB_SAT_ORBIT_CLOCK,
    SIM_TAB_IODE_CHANGES,
    SIM_TAB_SAT_BIAS,
    SIM_TAB_RCV_CLOCK,
    SIM_TAB_RCV_BIAS,
    SIM_TAB_TROPO,
    SIM_TAB_IONO,
    SIM_TAB_ARCS,
    SIM_TAB_SLIPS,
    SIM_TAB_OUTAGES,
    SIM_NTAB
};

/** @brief State of a SHA-256 computation. */
typedef struct {
    uint32_t h[8];   /**< hash state */
    uint8_t buf[64]; /**< partial block */
    uint64_t len;    /**< bytes hashed so far */
} sim_sha256_t;

/** @brief Key of one random stream (sim_stream()). */
typedef struct {
    uint64_t key[2];
} sim_stream_t;

/** @brief One simulated signal. Signal i fills observation slot i. */
typedef struct {
    char name[4];  /**< name of the specification, e.g. "L1C" */
    uint8_t code;  /**< observation code (CODE_???) */
    double freq;   /**< carrier frequency (Hz) */
    double lambda; /**< carrier wavelength (m) */
} sim_sig_t;

#define SIM_MAXPARAM 5 /* max number of parameters of a builtin model */

/** @brief One effective parameter of a builtin model, as the manifest holds it. */
typedef struct {
    const char* key; /**< key of the configuration */
    const char* str; /**< value of a key that takes a name; NULL for a number */
    double num;      /**< value of a key that takes a number */
    int integer;     /**< 1: the type of the key is integer, not real */
} sim_param_t;

/** @brief Parameters of the noise or of the multipath of a station. */
typedef struct {
    double code, phase; /**< code_sigma_m, phase_sigma_m */
    double tau;         /**< tau_s (multipath only) */
    int cosecant;       /**< elevation_dependence = "cosecant" */
} sim_err_t;

/** @brief Parameters of the builtin models (sim-input.md section 1.5). */
typedef struct {
    double clk_sigma, clk_tau;             /**< rcv_clock: sigma_s, tau_s */
    double sat_code_sigma, sat_code_intra; /**< sat_code_bias: sigma_m, intra_freq_sigma_m */
    double rcv_code_sigma;                 /**< rcv_code_bias: sigma_m */
    double vtec_min, vtec_amp;             /**< ionosphere: vtec_min_tecu, vtec_amplitude_tecu */
    double zwd_sigma, zwd_tau;             /**< troposphere: sigma_m, tau_s */
    double grad_n, grad_e;                 /**< troposphere: grad_n_m, grad_e_m */
    sim_err_t noise, mp;                   /**< noise and multipath of every station */
    double slip_sig, slip_sat, slip_sta;   /**< slips: signal_, satellite_, station_rate_per_h */
    double slip_lli;                       /**< slips: lli_fraction */
    int slip_max;                          /**< slips: max_delta_cyc */
    double out_rate, out_len, out_reset;   /**< outages: rate_per_day, mean_length_s, reset_rate_per_day */
} sim_par_t;

/** @brief One station of the station file. */
typedef struct {
    char name[SIM_MAXNAME];      /**< station name: the identifier everywhere */
    char xyz[3][32];             /**< coordinates as written in the station file */
    double rr[3];                /**< true position, ECEF (m) */
    double pos[3];               /**< true position, geodetic {lat,lon,h} (rad,rad,m) */
    char antenna[SIM_MAXLABEL];  /**< free-form label, copied through */
    char receiver[SIM_MAXLABEL]; /**< free-form label, copied through */
    char tier[SIM_MAXLABEL];     /**< free-form label, copied through */
    sim_err_t noise, mp;         /**< its noise and multipath, of the builtin model or of an external file */
} sim_sta_t;

/** @brief One input file of the configuration, as the manifest lists it. */
typedef struct {
    const char* role;          /**< "stations", "nav", "sp3", "clk" or "external" */
    int comp;                  /**< component of an external file, -1 = none */
    const char* path;          /**< its resolved path: a field of the configuration */
    char written[SIM_MAXPATH]; /**< its path as the configuration writes it */
    char sha256[65];           /**< SHA-256 of its content (hex) */
} sim_input_t;

#define SIM_MAXVAL 3 /* max number of values of a record of an external series */

/** @brief The records of one key (station, satellite, signal) of an external series. */
typedef struct {
    int64_t* ms; /**< epochs, as offsets from the period start (ms), increasing */
    double* val; /**< values: nval of the series per record */
    int n, nmax; /**< number of records, and of those there is room for */
} sim_records_t;

/** @brief An external time series of a component. */
typedef struct {
    const char* file; /**< path, for messages */
    int comp;         /**< component (SIM_COMP_???) */
    int interp;       /**< SIM_INTERP_??? */
    int nval;         /**< number of values of a record */
    int nsig;         /**< number of signals the keys tell apart */
    int nrec;         /**< number of keys */
    sim_records_t* rec;
} sim_series_t;

/** @brief One row of a schedule of slips, or a part of one: the slips of a station at an observation epoch. */
typedef struct {
    int64_t k;     /**< observation epoch it applies at, as an index in the whole period */
    int sat;       /**< satellite number, 0: all */
    int sig;       /**< signal index, -1: all */
    int64_t delta; /**< size (cycles), 0: random */
    int lli;       /**< 1: the loss-of-lock indicator is set */
    int line;      /**< line of the file */
} sim_sliprow_t;

/** @brief One outage of a station. */
typedef struct {
    int64_t start, end; /**< bounds, as offsets from the period start (ms), end not included */
    int64_t k0, k1;     /**< observation epochs without observations: k0 <= k < k1; none when equal */
    int kind;           /**< SIM_OUT_??? */
    int line;           /**< line of the file, 0: builtin */
} sim_outage_t;

/** @brief Slips and outages of one station. */
typedef struct {
    sim_sliprow_t* slip; /**< rows of an external schedule, in the order of their epochs */
    int nslip, nslipmax;
    sim_outage_t* out; /**< outages that act on an observation epoch of the period, in time order */
    int nout, noutmax;
} sim_events_t;

/** @brief Random streams of the slips of one station and satellite. */
typedef struct {
    sim_stream_t sat;             /**< events of the satellite */
    sim_stream_t sig[SIM_MAXSIG]; /**< events and sizes of each signal */
} sim_slipstream_t;

/** @brief One slip that was injected: a row of `slips.csv`. */
typedef struct {
    int64_t k;     /**< first observation epoch of the new arc */
    int ista;      /**< station, as an index in sel[] of the configuration */
    int sat, sig;  /**< satellite number and signal index */
    int arc;       /**< arc_id of the new arc */
    int64_t delta; /**< size (cycles) */
    int lli;       /**< 1: the loss-of-lock indicator is set */
} sim_slip_t;

/** @brief A loaded `sim.toml`. Paths are resolved (sim-input.md section 1). */
typedef struct {
    char path[SIM_MAXPATH];         /**< the configuration file as given */
    char config_sha256[65];         /**< hash of the configuration (sim-input.md section 1.6) */
    char scenario[SIM_MAXSCENARIO]; /**< label of the scenario, copied to the manifest */
    int ninput;                     /**< number of input files */
    sim_input_t input[SIM_MAXINPUT];
    int64_t seed;        /**< random seed */
    gtime_t start, end;  /**< period (GPST), end not included */
    int64_t period_ms;   /**< length of the period (ms) */
    int64_t interval_ms; /**< epoch interval (ms) */
    int64_t nepoch;      /**< number of epochs of the period */
    int navsys;          /**< systems (SYS_???) */
    int nsig;            /**< number of signals */
    sim_sig_t sig[SIM_MAXSIG];
    int sigorder[SIM_MAXSIG]; /**< signal indices in the order of the signal names */
    int nsat;                 /**< number of satellites of the selected systems */
    int sat[MAXSAT];          /**< their numbers, in the order of their ids ("G01" < "G02") */
    double elmask;            /**< elevation mask (rad) */
    int mapf;                 /**< tropospheric mapping function (SIM_MAPF_???) */
    char stafile[SIM_MAXPATH];
    int nsta;
    sim_sta_t* sta; /**< stations, in the order of the station file */
    int mode;       /**< orbit and clock mode (SIM_ORB_???) */
    int nnav, nsp3, nclk;
    char nav[SIM_MAXFILE][SIM_MAXPATH];
    char sp3[SIM_MAXFILE][SIM_MAXPATH];
    char clk[SIM_MAXFILE][SIM_MAXPATH];
    int source[SIM_NCOMP];            /**< source of each component (SIM_SRC_???) */
    char ext[SIM_NCOMP][SIM_MAXPATH]; /**< file of an external component */
    int interp[SIM_NCOMP];            /**< its interpolation (SIM_INTERP_???), -1: not a time series */
    sim_series_t* series[SIM_NCOMP];  /**< its records, read by sim_load_series(); NULL: not a time series */
    sim_events_t* events;             /**< slips and outages per station in sta[], set by sim_load_events() */
    sim_par_t par;                    /**< parameters of the builtin models */
    char outdir[SIM_MAXPATH];         /**< dataset directory */
    int64_t rate_ms[SIM_NRATE];       /**< table rates (ms) */
    char frame[8];                    /**< reference frame of the truth, set by sim_load_products() */
    int nsel;                         /**< number of stations this run generates */
    int* sel;                         /**< their indices in sta[], in the order of the station names */
    int64_t k0, k1;                   /**< observation epochs this run generates: k0 <= k < k1 */
    int64_t span_ms[2];               /**< span of the run as offsets from the period start (ms), end not included */
    int partial;                      /**< 1: the run generates a part, not every station and the whole period */
    int overwrite;                    /**< 1: replace the files that a manifest in the output directory lists */
} sim_cfg_t;

/** @brief Satellite biases of the builtin models, by satellite number - 1 and signal index. */
typedef struct {
    double code[MAXSAT][SIM_MAXSIG];  /**< code bias of the observed signals (m) */
    double phase[MAXSAT][SIM_MAXSIG]; /**< phase bias of the observed signals (cycles) */
    double datum[MAXSAT][2];          /**< code bias of the clock-datum signals L1W, L2W (m) */
} sim_satbias_t;

/** @brief Receiver clock of one station: a first-order Gauss-Markov process. */
typedef struct {
    sim_stream_t stream; /**< random stream of the station */
    double phi, q;       /**< transition factor and deviation of the driving noise (s) */
    double sigma;        /**< stationary deviation (s) */
    double x;            /**< clock at the last step (s) */
    int64_t k;           /**< number of steps taken */
    int on;              /**< 0: the component is off and the clock is zero */
} sim_clock_t;

/** @brief Zenith wet delay of one station: a mean and a first-order Gauss-Markov process on 30 s nodes. */
typedef struct {
    sim_stream_t stream; /**< random stream of the station */
    double phi, q;       /**< transition factor and deviation of the driving noise (m) */
    double sigma;        /**< stationary deviation (m) */
    double x[2];         /**< process at the nodes k - 1 and k (m) */
    int64_t k;           /**< later one of the two nodes */
} sim_tropo_t;

/** @brief Zenith delays and gradients of a station at an epoch. */
typedef struct {
    double zhd, zwd;       /**< zenith hydrostatic and wet delay (m) */
    double grad_n, grad_e; /**< gradients to the north and to the east (m) */
} sim_zenith_t;

/** @brief Multipath of one station, satellite and signal: first-order Gauss-Markov processes of deviation 1. */
typedef struct {
    sim_stream_t stream; /**< random stream */
    double phi, q;       /**< transition factor and deviation of the driving noise */
    double code, phase;  /**< code and phase process at the last step */
} sim_mp_t;

/** @brief Global Mapping Function at one place: what does not depend on time and elevation. */
typedef struct {
    double lat, hgt; /**< latitude (rad) and ellipsoidal height (m) */
    double ahm, aha; /**< hydrostatic coefficient a: mean and annual amplitude */
    double awm, awa; /**< wet coefficient a: mean and annual amplitude */
} sim_gmf_t;

/** @brief One arc: a continuous tracking interval of a station, satellite and signal. */
typedef struct {
    int sat, sig;         /**< satellite number and signal index */
    int id;               /**< arc_id, from 1 per station, satellite and signal */
    int64_t kstart, kend; /**< first and last observation epoch, as indices in the whole period */
    int64_t n;            /**< integer ambiguity (cycles) */
    int sreason, ereason; /**< SIM_ARC_??? */
} sim_arc_t;

/** @brief Truth of one satellite at a GPST epoch: a row of `sat_orbit_clock.csv`. */
typedef struct {
    double rs[3];   /**< true position, ECEF at the epoch (m) */
    double clk;     /**< true clock without the periodic relativistic term (s) */
    int has_brdc;   /**< 1: a broadcast record is current, and the fields below are set */
    int iode, svh;  /**< its issue of data and its health word */
    double rb[3];   /**< broadcast position (m) */
    double bclk;    /**< broadcast clock without the periodic relativistic term (s) */
    double drac[3]; /**< truth minus broadcast: radial, along-track, cross-track (m) */
    double dclk;    /**< truth minus broadcast clock (m) */
} sim_satrow_t;

/*----------------------------------------------------------------------------
 * sim.c
 *---------------------------------------------------------------------------*/

/**
 * @brief Report an error of `mrtk sim` on stderr.
 * @param[in] format  printf format, without the trailing newline
 * @return 0, so that a caller can `return sim_error(...)`
 */
int sim_error(const char* format, ...);

/**
 * @brief Report a warning of `mrtk sim` on stderr.
 * @param[in] format  printf format, without the trailing newline
 */
void sim_warning(const char* format, ...);

/**
 * @brief Read the navigation, orbit and clock files the mode uses.
 * @param[in,out] cfg  configuration; receives the reference frame of the truth
 * @param[in,out] nav  navigation data, zeroed by the caller
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_load_products(sim_cfg_t* cfg, nav_t* nav);

/*----------------------------------------------------------------------------
 * sim_config.c
 *---------------------------------------------------------------------------*/

/**
 * @brief Load and validate a configuration file.
 *
 * Every key the specification does not define is an error, and so is a value
 * the specification defines but this version does not implement. The input
 * files that a valid configuration names are hashed, and with them the
 * configuration (sim-input.md section 1.6).
 *
 * @param[in]  path  configuration file (`sim.toml`)
 * @param[out] cfg   configuration, zeroed by the caller; release with sim_free_config()
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_load_config(const char* path, sim_cfg_t* cfg);

/**
 * @brief Release what sim_load_config(), sim_select(), sim_load_series() and sim_load_events() allocated.
 * @param[in,out] cfg  configuration
 */
void sim_free_config(sim_cfg_t* cfg);

/**
 * @brief Select the part of the dataset that this run generates.
 * @param[in,out] cfg       loaded configuration
 * @param[in]     stations  comma-separated station names, or NULL for all
 * @param[in]     start     start of the span (GPST, as `period.start`), or NULL for the whole period
 * @param[in]     end       end of the span, not included; NULL exactly when `start` is
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_select(sim_cfg_t* cfg, const char* stations, const char* start, const char* end);

/**
 * @brief Time at an offset from the period start.
 * @param[in] cfg  configuration
 * @param[in] ms   offset (ms)
 * @return the time, built from whole milliseconds so that no rounding error accumulates
 */
gtime_t sim_time(const sim_cfg_t* cfg, int64_t ms);

/**
 * @brief Time of an observation epoch (the receiver clock reading).
 * @param[in] cfg  configuration
 * @param[in] k    epoch index in the period, 0 at the period start
 * @return `start + k * interval`, computed from k so that it does not depend on where a run starts
 */
gtime_t sim_epoch(const sim_cfg_t* cfg, int64_t k);

/**
 * @brief Read a time of the form `YYYY-MM-DDThh:mm:ss[.sss]` (GPST).
 * @param[in]  str   text
 * @param[out] time  time
 * @return 1 on success, 0 when the text has another form
 */
int sim_parse_time(const char* str, gtime_t* time);

/**
 * @brief Offset of a time from the period start.
 * @param[in] cfg   configuration
 * @param[in] time  time (GPST)
 * @return offset (ms)
 */
int64_t sim_offset(const sim_cfg_t* cfg, gtime_t time);

/**
 * @brief Cut the next field of a CSV line, without the blanks around it.
 * @param[in,out] line  rest of the line, NULL after the last field; it is modified
 * @return the field, or NULL when the line has no further one
 */
char* sim_csv_field(char** line);

/**
 * @brief Whether a text is a station name of the specification.
 * @param[in] name  Text
 * @return 1 = 1 to SIM_MAXNAME - 1 letters, digits, '_' and '-', 0 = not
 */
int sim_valid_name(const char* name);

/**
 * @brief Write a time of the period as `YYYY-MM-DDThh:mm:ss.sss` (GPST).
 * @param[in]  cfg  configuration
 * @param[in]  ms   offset from the period start (ms)
 * @param[out] str  24 characters with the terminator
 */
void sim_time_str(const sim_cfg_t* cfg, int64_t ms, char* str);

/**
 * @brief Name of a component, as in `[components.<name>]`.
 * @param[in] comp  component (SIM_COMP_???)
 * @return the name
 */
const char* sim_comp_name(int comp);

/**
 * @brief Write a real number as the manifest and the hashes hold it.
 *
 * C's `%.17g`, with `.0` added when that has no decimal point (`3600.0`,
 * `1.0e-08`): the text always reads as a real number and gives the same
 * double back.
 *
 * @param[in]  val  a finite number
 * @param[out] str  32 characters with the terminator
 */
void sim_real_str(double val, char* str);

/**
 * @brief Effective parameters of a builtin component, defaults included, sorted by key.
 * @param[in]  cfg   configuration
 * @param[in]  comp  component (SIM_COMP_???)
 * @param[out] par   the parameters
 * @return number of parameters; 0 when the component is not builtin or has no parameter
 */
int sim_params(const sim_cfg_t* cfg, int comp, sim_param_t par[SIM_MAXPARAM]);

/*----------------------------------------------------------------------------
 * sim_sha256.c, sim_rng.c
 *---------------------------------------------------------------------------*/

/** @brief Start a SHA-256 computation. */
void sim_sha256_init(sim_sha256_t* ctx);

/** @brief Add `n` bytes of `data` to a SHA-256 computation. */
void sim_sha256_update(sim_sha256_t* ctx, const void* data, size_t n);

/** @brief Finish a SHA-256 computation; `digest` receives 32 bytes. */
void sim_sha256_final(sim_sha256_t* ctx, uint8_t* digest);

/** @brief Write a 32-byte digest as 64 lower-case hexadecimal digits and a terminator. */
void sim_sha256_hex(const uint8_t* digest, char* hex);

/**
 * @brief SHA-256 of the content of a file.
 * @param[in]  path  file
 * @param[out] hex   64 hexadecimal digits and a terminator
 * @return 1 on success, 0 when the file cannot be opened or read (reported on stderr)
 */
int sim_sha256_file(const char* path, char* hex);

/**
 * @brief Key of the random stream that a set of names identifies.
 *
 * A name that does not apply is the empty string: a satellite bias has no
 * station, a receiver bias no satellite. Names, not internal numbers, enter
 * the key, so a stream does not depend on the position of a station in the
 * station file or on how the program numbers satellites.
 *
 * @param[in]  seed     seed of the configuration
 * @param[in]  comp     what the stream is for, e.g. "noise"
 * @param[in]  station  station name or ""
 * @param[in]  sat      satellite id such as "G01", or ""
 * @param[in]  signal   signal name such as "L1C", or ""
 * @param[in]  arc      arc number, or 0
 * @param[out] stream   stream key
 */
void sim_stream(int64_t seed, const char* comp, const char* station, const char* sat, const char* signal, int64_t arc,
                sim_stream_t* stream);

/**
 * @brief Two random 64-bit words: a function of the stream, the counter and the draw only.
 * @param[in]  stream   stream key
 * @param[in]  counter  position in the stream, e.g. the epoch index from the period start
 * @param[in]  draw     which value at that position
 * @param[out] out      two words
 */
void sim_random(const sim_stream_t* stream, uint64_t counter, uint64_t draw, uint64_t* out);

/** @brief Uniform random number in [0, 1) (arguments as sim_random()). */
double sim_uniform(const sim_stream_t* stream, uint64_t counter, uint64_t draw);

/** @brief Standard normal random number (arguments as sim_random()). */
double sim_normal(const sim_stream_t* stream, uint64_t counter, uint64_t draw);

/** @brief Uniform random integer in [lo, hi] (other arguments as sim_random()). */
int64_t sim_integer(const sim_stream_t* stream, uint64_t counter, uint64_t draw, int64_t lo, int64_t hi);

/*----------------------------------------------------------------------------
 * sim_series.c : external time series
 *---------------------------------------------------------------------------*/

/**
 * @brief Read the external time series of the configuration.
 *
 * Of a series with stations only the records of the stations of the run are
 * kept, but every row of the file is checked. External satellite code biases
 * are checked against the clock datum, and an external receiver clock has a
 * value at every epoch of the period, also for a part.
 *
 * @param[in,out] cfg  configuration, after sim_select()
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_load_series(sim_cfg_t* cfg);

/**
 * @brief Release the external time series.
 * @param[in,out] cfg  configuration
 */
void sim_free_series(sim_cfg_t* cfg);

/**
 * @brief Value of an external series at an observation epoch (sim-input.md section 2.1).
 * @param[in]  cfg   configuration
 * @param[in]  comp  component (SIM_COMP_???) with an external series
 * @param[in]  sta   station, or NULL when the series has none
 * @param[in]  sat   satellite number, or 0 when the series has none
 * @param[in]  sig   signal index, or 0 when the series has none
 * @param[in]  ms    epoch, as an offset from the period start (ms)
 * @param[out] val   the values of the series
 * @return 1 on success, 0 when the series has no value there (reported on stderr)
 */
int sim_series_eval(const sim_cfg_t* cfg, int comp, const sim_sta_t* sta, int sat, int sig, int64_t ms, double* val);

/**
 * @brief Read the rows of an external CSV file (sim-input.md section 2).
 *
 * Checks what every external file has in common: the header, the number of
 * fields, the length of the lines, no NUL character.
 *
 * @param[in]     file    path
 * @param[in]     header  header row: the names of the columns, separated by commas
 * @param[in]     row     function that takes the fields of a row and its line number and returns 0 to stop
 * @param[in,out] arg     argument of that function
 * @param[out]    nrow    number of rows
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_read_csv(const char* file, const char* header, int (*row)(void* arg, char** field, int line), void* arg,
                 int* nrow);

/**
 * @brief Find a station by its name.
 * @param[in]  cfg   configuration, after sim_select()
 * @param[in]  name  station name
 * @param[out] used  1: a station that the run generates
 * @return its index in sta[], -1 when the station file does not have it
 */
int sim_find_station(const sim_cfg_t* cfg, const char* name, int* used);

/**
 * @brief Find a satellite by its identifier, in the form that the tables have (`G01`).
 * @param[in]  cfg   configuration
 * @param[in]  name  identifier
 * @param[out] used  1: a satellite of the selected systems
 * @return satellite number, 0 when the text is no such identifier
 */
int sim_find_satellite(const sim_cfg_t* cfg, const char* name, int* used);

/*----------------------------------------------------------------------------
 * sim_events.c : slips and outages
 *---------------------------------------------------------------------------*/

/**
 * @brief Name of a kind of outage, as in the schedule and in `outages.csv`.
 * @param[in] kind  SIM_OUT_???
 * @return the name
 */
const char* sim_outage_name(int kind);

/**
 * @brief Read the schedules of slips and outages, or draw the outages of the builtin model.
 *
 * Sets `cfg->events` for the stations of the run, over the whole period also
 * for a part. Rows of other stations are checked for their form only.
 *
 * @param[in,out] cfg  configuration, after sim_select()
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_load_events(sim_cfg_t* cfg);

/**
 * @brief Release the slips and outages.
 * @param[in,out] cfg  configuration
 */
void sim_free_events(sim_cfg_t* cfg);

/**
 * @brief Keys of the random streams of the slips of a satellite at a station.
 * @param[in]  cfg     configuration
 * @param[in]  sta     station
 * @param[in]  sat     satellite number, or 0 for the events of the whole station
 * @param[out] stream  streams; with `sat` = 0 only `stream->sat` is set
 */
void sim_slip_streams(const sim_cfg_t* cfg, const sim_sta_t* sta, int sat, sim_slipstream_t* stream);

/**
 * @brief Whether the builtin model has an event of a satellite or of a station at an epoch.
 * @param[in] cfg     configuration
 * @param[in] stream  streams of the satellite or of the station
 * @param[in] rate    rate of these events (1/h)
 * @param[in] k       epoch index in the period
 * @return 1 = every signal of the satellite, or of all satellites, slips
 */
int sim_slip_event(const sim_cfg_t* cfg, const sim_slipstream_t* stream, double rate, int64_t k);

/**
 * @brief Slip of the builtin model on one signal at an epoch.
 * @param[in]  cfg     configuration
 * @param[in]  stream  streams of the satellite
 * @param[in]  sig     signal index
 * @param[in]  k       epoch index in the period
 * @param[in]  event   1: the satellite or the station has an event at the epoch
 * @param[out] delta   size (cycles): it does not depend on what caused the slip
 * @param[out] lli     1: the loss-of-lock indicator is set
 * @return 1 = a slip, 0 = none (outputs not set)
 */
int sim_slip_builtin(const sim_cfg_t* cfg, const sim_slipstream_t* stream, int sig, int64_t k, int event,
                     int64_t* delta, int* lli);

/**
 * @brief Slip of a schedule on one signal at an epoch.
 * @param[in]  row     rows of the station at the epoch
 * @param[in]  n       their number
 * @param[in]  stream  streams of the satellite
 * @param[in]  sat     satellite number
 * @param[in]  sig     signal index
 * @param[out] delta   size (cycles)
 * @param[out] lli     1: the loss-of-lock indicator is set
 * @return 1 = a slip, 0 = none (outputs not set)
 */
int sim_slip_schedule(const sim_sliprow_t* row, int n, const sim_slipstream_t* stream, int sat, int sig, int64_t* delta,
                      int* lli);

/*----------------------------------------------------------------------------
 * sim_gmf.c : Global Mapping Function
 *---------------------------------------------------------------------------*/

/**
 * @brief Prepare the Global Mapping Function for one place.
 * @param[in]  pos  geodetic position {lat,lon,h} (rad,rad,m)
 * @param[out] gmf  coefficients of the place
 */
void sim_gmf_init(const double* pos, sim_gmf_t* gmf);

/**
 * @brief Global Mapping Function.
 * @param[in]  gmf   coefficients of sim_gmf_init()
 * @param[in]  mjd   modified Julian date
 * @param[in]  el    elevation (rad), positive
 * @param[out] mapw  wet mapping function
 * @return hydrostatic mapping function
 */
double sim_gmf(const sim_gmf_t* gmf, double mjd, double el, double* mapw);

/*----------------------------------------------------------------------------
 * sim_model.c : builtin models
 *---------------------------------------------------------------------------*/

/**
 * @brief Satellite code and phase biases of every satellite of the selected systems.
 * @param[in]  cfg  configuration
 * @param[out] sb   biases; zero for a component that is not builtin
 */
void sim_satbias_init(const sim_cfg_t* cfg, sim_satbias_t* sb);

/**
 * @brief Receiver code and phase biases of a station.
 * @param[in]  cfg    configuration
 * @param[in]  sta    station
 * @param[out] code   code bias per signal index (m)
 * @param[out] phase  phase bias per signal index (cycles)
 */
void sim_rcv_bias(const sim_cfg_t* cfg, const sim_sta_t* sta, double* code, double* phase);

/**
 * @brief Start the receiver clock of a station before the first epoch of the period.
 * @param[in]  cfg  configuration
 * @param[in]  sta  station
 * @param[out] clk  clock state
 */
void sim_clock_init(const sim_cfg_t* cfg, const sim_sta_t* sta, sim_clock_t* clk);

/**
 * @brief Receiver clock at the next observation epoch.
 *
 * The first call returns the clock of epoch 0 of the period and each further
 * call that of the next epoch. The process has to be stepped from epoch 0,
 * also when a run starts later.
 *
 * @param[in,out] clk  clock state
 * @return receiver clock reading minus GPST (s)
 */
double sim_clock_step(sim_clock_t* clk);

/**
 * @brief Integer ambiguity of an arc.
 * @param[in] cfg  configuration
 * @param[in] sta  station
 * @param[in] sat  satellite number
 * @param[in] sig  signal index
 * @param[in] arc  arc_id
 * @return ambiguity (cycles), an integer within +-SIM_AMB_MAX
 */
int64_t sim_ambiguity(const sim_cfg_t* cfg, const sim_sta_t* sta, int sat, int sig, int arc);

/**
 * @brief Key of the noise stream of one station, satellite and signal.
 * @param[in]  cfg     configuration
 * @param[in]  sta     station
 * @param[in]  sat     satellite number
 * @param[in]  sig     signal index
 * @param[out] stream  stream key for sim_noise()
 */
void sim_noise_stream(const sim_cfg_t* cfg, const sim_sta_t* sta, int sat, int sig, sim_stream_t* stream);

/**
 * @brief Thermal noise of one code and phase observation.
 * @param[in]  cfg     configuration
 * @param[in]  sta     station
 * @param[in]  stream  stream of sim_noise_stream()
 * @param[in]  k       epoch index in the period
 * @param[in]  el      elevation (rad)
 * @param[out] code    code noise (m)
 * @param[out] phase   phase noise (m)
 */
void sim_noise(const sim_cfg_t* cfg, const sim_sta_t* sta, const sim_stream_t* stream, int64_t k, double el,
               double* code, double* phase);

/**
 * @brief Start the multipath of one station, satellite and signal before the first epoch of the period.
 * @param[in]  cfg  configuration
 * @param[in]  sta  station
 * @param[in]  sat  satellite number
 * @param[in]  sig  signal index
 * @param[out] mp   state
 */
void sim_mp_init(const sim_cfg_t* cfg, const sim_sta_t* sta, int sat, int sig, sim_mp_t* mp);

/**
 * @brief Take the multipath to observation epoch k.
 *
 * It runs through the whole period whether or not the satellite is observed,
 * so it has to be called for every epoch from 0 on, also when a run starts later.
 *
 * @param[in]     k   epoch index in the period
 * @param[in,out] mp  state
 */
void sim_mp_step(int64_t k, sim_mp_t* mp);

/**
 * @brief Multipath of one code and phase observation at the epoch of the last step.
 * @param[in]  sta    station
 * @param[in]  mp     state
 * @param[in]  el     elevation (rad)
 * @param[out] code   code multipath (m)
 * @param[out] phase  phase multipath (m)
 */
void sim_mp_value(const sim_sta_t* sta, const sim_mp_t* mp, double el, double* code, double* phase);

/**
 * @brief Start the zenith wet delay of a station before the first epoch of the period.
 * @param[in]  cfg  configuration
 * @param[in]  sta  station
 * @param[out] trp  state
 */
void sim_tropo_init(const sim_cfg_t* cfg, const sim_sta_t* sta, sim_tropo_t* trp);

/**
 * @brief Zenith hydrostatic delay of a station, constant (sim-input.md section 1.5).
 * @param[in] sta  station
 * @return delay (m)
 */
double sim_zhd(const sim_sta_t* sta);

/**
 * @brief Zenith delays and gradients of a station.
 *
 * To be called with times that do not decrease. The wet delay before the
 * period start is that of the start.
 *
 * @param[in]     cfg  configuration
 * @param[in]     sta  station
 * @param[in]     ms   epoch, as an offset from the period start (ms)
 * @param[in,out] trp  state of sim_tropo_init()
 * @param[out]    zen  zenith delays and gradients; zero when the component is off
 * @return 1 on success, 0 when an external series has no value (reported on stderr)
 */
int sim_zenith(const sim_cfg_t* cfg, const sim_sta_t* sta, int64_t ms, sim_tropo_t* trp, sim_zenith_t* zen);

/**
 * @brief Slant tropospheric delay (sim-truth.md section 2).
 * @param[in] cfg   configuration (mapping function)
 * @param[in] sta   station
 * @param[in] gmf   coefficients of sim_gmf_init() for the station
 * @param[in] time  epoch (GPST)
 * @param[in] azel  azimuth and elevation (rad)
 * @param[in] zen   zenith delays and gradients
 * @return delay (m)
 */
double sim_slant(const sim_cfg_t* cfg, const sim_sta_t* sta, const sim_gmf_t* gmf, gtime_t time, const double* azel,
                 const sim_zenith_t* zen);

/**
 * @brief Slant TEC of the builtin ionosphere (sim-input.md section 1.5).
 * @param[in] cfg   configuration
 * @param[in] pos   geodetic position of the station {lat,lon,h} (rad,rad,m)
 * @param[in] time  epoch (GPST)
 * @param[in] azel  azimuth and elevation (rad)
 * @return slant TEC (TECU)
 */
double sim_stec(const sim_cfg_t* cfg, const double* pos, gtime_t time, const double* azel);

/*----------------------------------------------------------------------------
 * sim_gen.c : satellite truth and observations
 *---------------------------------------------------------------------------*/

/**
 * @brief The broadcast record that is current at an observation epoch.
 * @param[in] nav   navigation data
 * @param[in] teph  observation epoch
 * @param[in] sat   satellite number
 * @return the record, or NULL when the navigation data has none that is valid at the epoch
 */
const eph_t* sim_current_brdc(const nav_t* nav, gtime_t teph, int sat);

/**
 * @brief True satellite position, velocity and clock at a GPST time.
 *
 * In mode `final-product` there is no truth outside the records of the products
 * nor between two of them with missing epochs between them.
 *
 * @param[in]  cfg   configuration (orbit and clock mode)
 * @param[in]  nav   navigation data
 * @param[in]  time  time (GPST)
 * @param[in]  teph  observation epoch that selects the broadcast record
 * @param[in]  sat   satellite number
 * @param[out] rs    position and velocity, ECEF at `time` {x,y,z,vx,vy,vz} (m|m/s)
 * @param[out] dts   effective clock {bias,drift} (s|s/s), periodic relativistic term included
 * @return 1 on success, 0 when the mode has no truth for the satellite at that time
 */
int sim_sat_truth(const sim_cfg_t* cfg, const nav_t* nav, gtime_t time, gtime_t teph, int sat, double* rs, double* dts);

/**
 * @brief Truth of a satellite at a GPST epoch, as the truth tables hold it.
 * @param[in]  cfg   configuration
 * @param[in]  nav   navigation data
 * @param[in]  time  epoch (GPST); it also selects the broadcast record
 * @param[in]  sat   satellite number
 * @param[out] row   truth and broadcast values
 * @return 1 on success, 0 when the mode has no truth for the satellite at that time
 */
int sim_sat_row(const sim_cfg_t* cfg, const nav_t* nav, gtime_t time, int sat, sim_satrow_t* row);

/**
 * @brief Azimuth and elevation of a satellite above the horizon of a station at a GPST epoch.
 * @param[in]  cfg   configuration
 * @param[in]  nav   navigation data
 * @param[in]  sta   station
 * @param[in]  time  epoch (GPST), the receive time
 * @param[in]  sat   satellite number
 * @param[out] azel  azimuth and elevation (rad)
 * @return 1 on success, 0 when the satellite is below the horizon or has no truth
 */
int sim_sat_azel(const sim_cfg_t* cfg, const nav_t* nav, const sim_sta_t* sta, gtime_t time, int sat, double* azel);

/**
 * @brief Generate the observation files of the selected stations and `arcs.csv`.
 * @param[in] cfg  configuration
 * @param[in] nav  navigation data
 * @param[in] sb   satellite biases
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_generate(const sim_cfg_t* cfg, const nav_t* nav, const sim_satbias_t* sb);

/*----------------------------------------------------------------------------
 * sim_truth.c : output directory, truth tables and manifest
 *---------------------------------------------------------------------------*/

/**
 * @brief Check the output directory before anything is written.
 *
 * A directory that holds anything is an error, so that files of an earlier
 * run never mix with new ones. With `overwrite`, the files that the manifest
 * in the directory lists are removed first, and nothing else.
 *
 * @param[in] cfg  configuration
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_prepare_output(const sim_cfg_t* cfg);

/**
 * @brief Open a truth table for writing and write its header row.
 * @param[in] cfg  configuration
 * @param[in] tab  table (SIM_TAB_???)
 * @return the file, or NULL on error (reported on stderr)
 */
FILE* sim_table_open(const sim_cfg_t* cfg, int tab);

/**
 * @brief Close a file that was written, and report a write error.
 * @param[in] fp    file
 * @param[in] name  its name, for the message
 * @return 1 on success, 0 on a write error (reported on stderr)
 */
int sim_close(FILE* fp, const char* name);

/**
 * @brief Write the arcs of one station to `arcs.csv`, in the order of the table.
 * @param[in]     fp    `arcs.csv`
 * @param[in]     cfg   configuration
 * @param[in]     sta   station
 * @param[in,out] arcs  arcs of the station; sorted by this function
 * @param[in]     n     number of arcs
 */
void sim_write_arcs(FILE* fp, const sim_cfg_t* cfg, const sim_sta_t* sta, sim_arc_t* arcs, int n);

/**
 * @brief Write `slips.csv`.
 * @param[in]     cfg    configuration
 * @param[in,out] slips  slips of the run, of every station; sorted by this function
 * @param[in]     n      number of slips
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_write_slips(const sim_cfg_t* cfg, sim_slip_t* slips, int n);

/**
 * @brief Write the truth tables that do not come out of the observation pass.
 * @param[in] cfg  configuration
 * @param[in] nav  navigation data
 * @param[in] sb   satellite biases
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_write_tables(const sim_cfg_t* cfg, const nav_t* nav, const sim_satbias_t* sb);

/**
 * @brief Write `manifest.json`.
 *
 * A run writes it twice: with the status `incomplete` before the first file of
 * the dataset, so that an interrupted run leaves a directory that says so and
 * lists its files, and with the status `complete` after the last one. The file
 * is replaced as a whole (written under another name and renamed).
 *
 * @param[in] cfg       configuration
 * @param[in] complete  1 = every file of the dataset is written, 0 = not yet
 * @return 1 on success, 0 on error (reported on stderr)
 */
int sim_write_manifest(const sim_cfg_t* cfg, int complete);

#endif /* MRTK_SIM_H */
