# Using MRTKLIB as a Library

MRTKLIB builds a static C library, `mrtklib`, which another CMake project can bring in and call from C or C++. This page shows how, and what the library expects from the program that links it.

## Requirements

- Linux (GCC or Clang) or macOS (Apple Clang). Windows and MSVC are not supported.
- CMake 3.15 or later.
- A C11 compiler. MRTKLIB enables the C language for itself, so a project that enables only C++ works, but a C compiler must be installed.
- zlib, the threads library and the math library (and `librt` on Linux). `mrtklib::mrtklib` passes them on: the program does not link them by hand.

The library is static. `BUILD_SHARED_LIBS=ON` in the enclosing project does not change that. A project that links `mrtklib` into a shared library of its own needs position-independent code: set `CMAKE_POSITION_INDEPENDENT_CODE ON` before adding MRTKLIB.

## add_subdirectory

With MRTKLIB in a subdirectory of the project, for example as a git submodule:

```cmake
cmake_minimum_required(VERSION 3.15)
project(example_app LANGUAGES CXX)

add_subdirectory(external/MRTKLIB)

add_executable(app main.cpp)
target_compile_features(app PRIVATE cxx_std_17)
target_link_libraries(app PRIVATE mrtklib::mrtklib)
```

`mrtklib::mrtklib` carries the include directories, the compile definitions that fix the layout of the public structs, and the libraries `mrtklib` needs. Add none of them by hand.

## FetchContent

```cmake
cmake_minimum_required(VERSION 3.15)
project(example_app LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(mrtklib
    GIT_REPOSITORY https://github.com/h-shiono/MRTKLIB.git
    GIT_TAG        0123456789abcdef0123456789abcdef01234567  # a full commit hash
)
FetchContent_MakeAvailable(mrtklib)

add_executable(app main.cpp)
target_compile_features(app PRIVATE cxx_std_17)
target_link_libraries(app PRIVATE mrtklib::mrtklib)
```

Pin `GIT_TAG` to a full commit hash, or to a release tag (`vX.Y.Z`), so that every build gets the same sources; a branch name follows whatever is pushed to it. Library use needs a version later than v0.7.20. To build against a local checkout instead, pass `-DFETCHCONTENT_SOURCE_DIR_MRTKLIB=/path/to/MRTKLIB`; nothing is downloaded then.

## Installing and find_package

Installing MRTKLIB as a CMake package and using it with `find_package(mrtklib CONFIG)` is not available yet. Use `add_subdirectory` or `FetchContent`.

## A minimal program

```cpp
#include <mrtklib/rtklib.h>

#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    // nav_t is large: allocate it on the heap.
    nav_t* nav = static_cast<nav_t*>(std::calloc(1, sizeof(nav_t)));
    if (!nav || readrnx(argv[1], 0, "", nullptr, nav, nullptr) != 1) return 1;

    const double ep[6] = {2010, 7, 1, 0, 0, 0};
    const gtime_t t = epoch2time(ep);
    double rs[6], dts[2], var;
    int svh;
    if (satpos(t, t, satno(SYS_GPS, 2), EPHOPT_BRDC, nav, rs, dts, &var, &svh)) {
        std::printf("G02 %.3f %.3f %.3f m\n", rs[0], rs[1], rs[2]);
    }
    freenav(nav, 0xFF);
    std::free(nav);
    return 0;
}
```

The headers declare their functions inside `extern "C"`: include them directly, without a wrapper of your own. Several structs are megabytes in size (`rtksvr_t` about 51 MB, `rtcm_t` about 7.5 MB, `nav_t` and `rtk_t` large as well); allocate them with `calloc`, never on the stack.

## Which headers

- `<mrtklib/rtklib.h>`: the RTKLIB-style API in one header (time, coordinates, RINEX, ephemerides, positioning, streams).
- `<mrtklib/mrtk_*.h>`: one module each, when a program needs only part of it. Every header compiles on its own, in C11 and in C++17.
- `<mrtklib/mrtklib.h>`: the version macros (`MRTKLIB_VERSION_STRING`) and `mrtk_context_new()`.

The source tree also has `include/rtklib.h`, which only forwards to `<mrtklib/rtklib.h>` for older code inside MRTKLIB; programs use the `mrtklib/` path.

## CMake options

| Option | Standalone | Embedded | Effect |
|--------|:----------:|:--------:|--------|
| `MRTK_BUILD_APPS` | ON | OFF | The `mrtk` application (and `mrtk_web` under Emscripten) |
| `MRTK_BUILD_TESTS` | ON | OFF | The test suite. Needs `MRTK_BUILD_APPS`; standalone only |
| `MRTK_BUILD_DOCS` | ON | OFF | The `mrtk_doc` Doxygen target, when Doxygen is found (`doc` too, standalone) |
| `MRTK_BUILD_UTILS` | OFF | OFF | The tools under `util/` (`-DBUILD_UTILS=ON` still works standalone) |
| `MRTK_INSTALL` | ON | OFF | The install rules of MRTKLIB |
| `MRTK_USE_LAPACK` | ON | OFF | An external BLAS/LAPACK for the matrix operations; OFF: internal |
| `MRTK_DETERMINISTIC_BLAS` | OFF | OFF | Single-threaded OpenBLAS; needs `MRTK_USE_LAPACK=ON` |

*Standalone* is MRTKLIB configured on its own; *embedded* is MRTKLIB added by another project. The column is the default; set an option before `add_subdirectory` or `FetchContent_MakeAvailable` (`set(MRTK_USE_LAPACK ON)`) or on the command line to change it.

Embedded, MRTKLIB defines the library target and nothing else: no application, test, fuzz harness, documentation target or install rule, no search for Python, Doxygen or BLAS/LAPACK, and no test data download. Its options are all named `MRTK_*`. `MRTK_BUILD_TESTS=ON` is an error when embedded; to run the tests, configure MRTKLIB on its own (`cmake --preset default`, `cmake --build build`, then `ctest --test-dir build`).

## Compiler settings

MRTKLIB compiles its own sources with `-O3 -ansi -pedantic -g -Wall`, and the library with `-std=c11`. These options apply to the directory of MRTKLIB and to `mrtklib`; the enclosing project, its targets and its cache keep their own settings.

In the other direction, CMake hands the enclosing project's `CMAKE_C_FLAGS` and its directory-wide options (`add_compile_options`, `add_compile_definitions`) down to MRTKLIB. Do not put options there that change floating-point results, such as `-ffast-math`: they change the positioning results of MRTKLIB as well.

## Progress callbacks

`postpos()` and `convrnx()` report progress through three functions, which the library calls and the program may define:

```c
int  showmsg(const char* format, ...);   /* nonzero: abort the processing */
void settspan(gtime_t ts, gtime_t te);
void settime(gtime_t time);
```

The library has a default for each: `showmsg()` prints nothing and returns 0, the other two do nothing. A program that wants the messages defines the function itself; it can replace any one of them and keep the defaults of the others:

```cpp
#include <mrtklib/rtklib.h>   // declares showmsg() with C linkage
#include <cstdarg>
#include <cstdio>

int showmsg(const char* format, ...) {
    va_list ap;
    va_start(ap, format);
    std::vfprintf(stderr, format, ap);
    va_end(ap);
    std::fputc('\n', stderr);
    return 0;
}
```

- In C++, include the header before the definition (or write the definition inside `extern "C"`). Otherwise the definition gets a C++ name, the library does not see it, and the default is used without a warning.
- The defaults are three members of the static archive, and the linker takes a member only for a symbol that is still undefined. Define the callbacks in an object file of the program, or in a library that is linked before `mrtklib`. A definition in a static library linked after `mrtklib` comes too late and the default is used.
- Do not link `mrtklib` with `--whole-archive` (GNU ld) or `-force_load` (Apple ld): both take every member, the defaults included, and a program that defines a callback then has duplicate symbols.

## BLAS and LAPACK

The matrix operations of MRTKLIB use either an external BLAS/LAPACK or internal routines. Embedded, the default is the internal routines (`MRTK_USE_LAPACK=OFF`): MRTKLIB then does not look for BLAS or LAPACK, links none, sets no `BLA_*` variable, and takes nothing from a LAPACK the enclosing project found. The project can use Accelerate, OpenBLAS or any other BLAS for its own code.

With `MRTK_USE_LAPACK=ON`, MRTKLIB calls `find_package(LAPACK)` in its own directory, as a standalone build does. The `BLA_*` variables of the enclosing project (`BLA_VENDOR`, `BLA_STATIC`) apply to that search; MRTKLIB does not change them. MRTKLIB requires an LP64 BLAS/LAPACK (32-bit integers); a `BLA_SIZEOF_INTEGER` other than 4 is an error with this option, and without it MRTKLIB ignores the variable.

`MRTK_DETERMINISTIC_BLAS=ON` (with `MRTK_USE_LAPACK=ON`) requires OpenBLAS and sets it to one thread when the program starts (`openblas_set_num_threads(1)`, from a constructor in `mrtk_mat.c`). That setting belongs to the process: the program's own calls into the same OpenBLAS also run on one thread, and a later `openblas_set_num_threads()` of the program also changes the thread count of MRTKLIB and with it the reproducibility.

The backend is chosen when `mrtklib` is built and is part of the library; the program that links it cannot switch it afterwards.

## Numerical reproducibility

With the internal routines, or with single-threaded OpenBLAS, a given build of the library gives the same results from run to run. Across CPUs, compilers, compiler versions or optimisation flags, results can differ in the last bits, and a marginal ambiguity-resolution decision can then go the other way; bit-identical results across such changes are not guaranteed. A threaded BLAS (Accelerate, multi-threaded OpenBLAS) can differ from run to run.

## Struct layout and versions

`NFREQ`, `NEXOBS`, `MAXOBS` and the system switches `ENAGLO`, `ENAGAL`, `ENAQZS`, `ENACMP`, `ENAIRN` and `ENALEO` change the size and layout of the public structs. `mrtklib::mrtklib` passes on the values the library was built with, and also `MRTK_USE_BUILD_CONFIG=1`: with it, `mrtk_foundation.h` compares these macros with the build-time values in the generated header `mrtklib/mrtk_build_config.h` and stops the compilation with `#error` on a difference. Do not define these macros in the program. `OBS_100HZ` and `MAXFREQ` change no struct and are not checked; they change only the program's own use of `DTTOL` and `MAXFREQ`, not the library.

A compilation that does not go through CMake defines no `MRTK_USE_BUILD_CONFIG` and is not checked; it must define the same values as the library build by hand.

MRTKLIB is at version 0.x and keeps no ABI compatibility between releases: public structs change size from one release to the next (the [changelog](https://github.com/h-shiono/MRTKLIB/blob/main/CHANGELOG.md) marks these changes). Rebuild the program whenever MRTKLIB is updated.

## Names the headers define

The headers come from RTKLIB and use its names. A program that includes them gets:

- About 580 macros, among them `PI`, `D2R`, `R2D`, `CLIGHT`, `AU`, `OMGE`, `RE_WGS84` and the `SYS_*`, `CODE_*`, `STRFMT_*`, `PMODE_*` families. The constants of `mrtk_const.h` are defined only when not defined already, so a program that defines `PI` (or another of them) first keeps its own value, and both definitions should agree.
- Functions without a prefix, such as `mat()`, `zeros()`, `filter()`, `solve()`, `lambda()`, `trace()`, `satpos()` and `readrnx()`, and the `toml_*` functions of the bundled TOML parser.

`MIN`, `MAX` and `SQR` are not in the public headers. Another RTKLIB-derived library, or another copy of the tomlc99 parser, in the same program gives duplicate symbols at link time; `include/mrtklib/rtklib.h` also uses the include guard `RTKLIB_H` of RTKLIB's own `rtklib.h`.

## WebAssembly

Under Emscripten the library passes on only `-sUSE_ZLIB=1`. The memory and runtime settings of the `mrtk` application (initial memory, stack size, `NODERAWFS`) are not passed on; a program that links `mrtklib` sets its own. The static data of the library needs about 63 MB when all of it is linked.
