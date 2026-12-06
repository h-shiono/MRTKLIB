/*------------------------------------------------------------------------------
 * mrtk_options.h : option string processing functions
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 * Copyright (C) 2023-2025 Cabinet Office, Japan
 * Copyright (C) 2024-2025 Lighthouse Technology & Consulting Co. Ltd.
 * Copyright (C) 2023-2025 Japan Aerospace Exploration Agency
 * Copyright (C) 2023-2025 TOSHIBA ELECTRONIC TECHNOLOGIES CORPORATION
 * Copyright (C) 2015- Mitsubishi Electric Corp.
 * Copyright (C) 2014 Geospatial Information Authority of Japan
 * Copyright (C) 2014 T.SUZUKI
 * Copyright (C) 2007-2023 T.TAKASU
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *----------------------------------------------------------------------------*/
/**
 * @file mrtk_options.h
 * @brief MRTKLIB Options Module — Configuration option parsing and system
 *        option management.
 *
 * This header provides the opt_t type for option table entries, functions
 * for loading/saving/converting options, and the system options interface
 * (sysopts, getsysopts, setsysopts, resetsysopts).
 * Extracted from the legacy options.c / rtklib.h with zero algorithmic changes.
 *
 * @note Functions declared here are implemented in mrtk_options.c.
 */
#ifndef MRTK_OPTIONS_H
#define MRTK_OPTIONS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "mrtklib/mrtk_opt.h"

/*============================================================================
 * Option Table Entry Type
 *===========================================================================*/

/**
 * @brief Option type for configuration file parsing.
 */
typedef struct {
    const char* name;    /**< option name */
    int format;          /**< option format (0:int,1:double,2:string,3:enum) */
    void* var;           /**< pointer to option variable */
    const char* comment; /**< option comment/enum labels/unit */
} opt_t;

/*============================================================================
 * Global Variables
 *===========================================================================*/

/**
 * @brief System options table.
 * @note Terminated with an entry where name[0]=='\\0'.
 */
extern opt_t sysopts[];

/*============================================================================
 * Option Functions
 *===========================================================================*/

/**
 * @brief Search option record.
 * @param[in] name  Option name
 * @param[in] opts  Options table (terminated with name="")
 * @return Option record (NULL: not found)
 */
opt_t* searchopt(const char* name, const opt_t* opts);

/**
 * @brief Convert string to option value.
 * @param[out] opt  Option
 * @param[in]  str  Option value string
 * @return Status (1:ok, 0:error)
 */
int str2opt(opt_t* opt, const char* str);

/**
 * @brief Convert option value to string.
 * @param[in]  opt  Option
 * @param[out] str  Option value string
 * @return Length of output string
 */
int opt2str(const opt_t* opt, char* str);

/**
 * @brief Convert option to string (keyword=value # comment).
 * @param[in]  opt   Option
 * @param[out] buff  Option string
 * @return Length of output string
 */
int opt2buf(const opt_t* opt, char* buff);

/**
 * @brief Load options from file.
 * @param[in]    file  Options file
 * @param[in,out] opts  Options table (terminated with name="")
 * @return Status (1:ok, 0:error)
 */
int loadopts(const char* file, opt_t* opts);

/**
 * @brief Save options to file.
 * @param[in] file     Options file
 * @param[in] mode     Write mode ("w":overwrite, "a":append; append is not
 *                     supported for a .toml file and returns 0)
 * @param[in] comment  Header comment (NULL: no comment)
 * @param[in] opts     Options table (terminated with name="")
 * @return Status (1:ok, 0:error)
 */
int saveopts(const char* file, const char* mode, const char* comment, const opt_t* opts);

/**
 * @brief Reset system options to default.
 */
void resetsysopts(void);

/**
 * @brief Get system options.
 * @param[out] popt  Processing options (NULL: no output)
 * @param[out] sopt  Solution options   (NULL: no output)
 * @param[out] fopt  File options       (NULL: no output)
 */
void getsysopts(prcopt_t* popt, solopt_t* sopt, filopt_t* fopt);

/**
 * @brief Set system options.
 * @param[in] prcopt  Processing options (NULL: default)
 * @param[in] solopt  Solution options   (NULL: default)
 * @param[in] filopt  File options       (NULL: default)
 */
void setsysopts(const prcopt_t* prcopt, const solopt_t* solopt, const filopt_t* filopt);

#define MRTK_OBSDEF_PPPSIG 0x1 /* apply prcopt.pppsig when no signals list is set */
#define MRTK_OBSDEF_NF_SET 0x4 /* opt->nf was given explicitly (mrtk post -f): keep it */

/**
 * @brief Build the signal plan (observation slot layout) of a run.
 *
 * Builds opt->sigplan, which the solvers (postpos(), rtksvrstart()) copy into
 * their nav_t and every decoder and RINEX reader of the run maps observation
 * codes to slots through (#600). Starts from the defaults, then applies the
 * signals list (prcopt.sigcfg) or, with MRTK_OBSDEF_PPPSIG and a correction
 * other than igs, the legacy pppsig selection.
 *
 * The CLAS engines own their layout (#606): for mode ppp-rtk or vrs-rtk the
 * plan is the claslib slot layout (GPS / QZSS L1, L2, L5; Galileo E1, -, E5a)
 * with the claslib QZSS L1 code priority, which those engines address by
 * slot. The mode alone selects it; the SSR2OSR modes, which index CSSR
 * signals and not slots, keep the list order. With a signals list the plan of
 * a CLAS engine then sets opt->nf to the highest slot (0-2) the listed GPS /
 * Galileo / QZSS bands occupy in that layout, unless nf was given apart from
 * the list (MRTK_OBSDEF_NF_SET, or an nf that differs from the signal count),
 * and resolves gps_frequency / qzs_frequency left unset (auto): l1+l5 when
 * the list has L5 but no L2, l1 when it has L1 only, the claslib default
 * (slot 1 = L2) otherwise.
 * Call it after resolve_correction() and before the options reach a solver;
 * loading options (getsysopts()) does not build the plan.
 *
 * @param[in,out] opt  Processing options (mode set, correction resolved)
 * @param[in] flags  MRTK_OBSDEF_PPPSIG | MRTK_OBSDEF_NF_SET
 */
void mrtk_apply_obsdef(prcopt_t* opt, int flags);

#ifdef __cplusplus
}
#endif

#endif /* MRTK_OPTIONS_H */
