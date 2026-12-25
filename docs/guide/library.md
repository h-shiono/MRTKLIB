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

Build and install the library once, then use it from any number of projects. The `library` preset builds the library alone, with the internal matrix operations, and installs it to `build-library/install` in the MRTKLIB tree:

```sh
cmake --preset library
cmake --build build-library
cmake --install build-library                          # to build-library/install
cmake --install build-library --prefix /opt/mrtklib    # or anywhere else
```

The installed tree:

```text
<prefix>/
  include/mrtklib/            the public headers, mrtk_version.h, mrtk_build_config.h
  lib/libmrtklib.a
  lib/cmake/mrtklib/          mrtklibConfig.cmake, mrtklibConfigVersion.cmake,
                              mrtklibTargets*.cmake, mrtklibBlas.cmake
```

`lib` and `include` follow `CMAKE_INSTALL_LIBDIR` and `CMAKE_INSTALL_INCLUDEDIR` (GNUInstallDirs), for example `lib64` on some Linux distributions. The package holds no path of the machine it was built on: the prefix can be moved or copied to another machine of the same platform.

A project then finds it by its prefix (`-DCMAKE_PREFIX_PATH=<prefix>`) or by its package directory (`-Dmrtklib_DIR=<prefix>/lib/cmake/mrtklib`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(example_app LANGUAGES CXX)

find_package(mrtklib CONFIG REQUIRED)

add_executable(app main.cpp)
target_compile_features(app PRIVATE cxx_std_17)
target_link_libraries(app PRIVATE mrtklib::mrtklib)
```

`mrtklib::mrtklib` carries the same include directory, compile definitions and libraries as with `add_subdirectory`; the package finds zlib and the threads library itself (`find_dependency`). It also sets `mrtklib_MATRIX_BACKEND` (`internal` or `lapack`), `mrtklib_LAPACK_PROVIDER` (`Accelerate`, `OpenBLAS` or `LAPACK+BLAS`), `mrtklib_DETERMINISTIC_BLAS` and `mrtklib_LAPACK_LIBRARIES`, so that a project can see what it links.

Without a version, `find_package` accepts the package it finds. To make sure it is the one the project was written for, ask for that version with `EXACT`, `find_package(mrtklib X.Y.Z EXACT CONFIG REQUIRED)`, where `X.Y.Z` is the version of the package you installed: the version file accepts that version only (major, minor and patch; `0.7` does not match `0.7.21`). The version is the one in `CMakeLists.txt` of the sources the package was built from, which a build of the development branch shares with the last release; `include/mrtklib/mrtk_version.h` of the installed tree shows it. A matching version does not make the struct layouts match: see [Struct layout and versions](#struct-layout-and-versions).

The install has two components. `cmake --install <build>` installs both; `--component` selects one:

| Component | Contents |
|-----------|----------|
| `Runtime` | The `mrtk` application, to `bin/` |
| `Development` | The static library, the headers and the CMake package |

The default preset installs to the MRTKLIB source tree (`bin/mrtk`) and therefore installs the application only: the library package is never installed into the source tree, where its headers would be found before the ones a build generates. This is checked when configuring and again by `cmake --install`, with the prefix given there (`--prefix`), `DESTDIR` and symbolic links taken into account; `cmake --install build-library --prefix "$PWD"` in the MRTKLIB tree stops before it writes anything. Inside the source tree the package may go only below a build directory (as `build-library/install`), and never into a build directory's `include/`.

An embedded MRTKLIB has no install rules. With `set(MRTK_INSTALL ON)` before `add_subdirectory`, the enclosing project's `cmake --install` installs the MRTKLIB package as well, in the components above.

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
| `MRTK_BUILD_SIM` | ON | ON | The subcommand `mrtk sim` in the application, and its tests; no effect without `MRTK_BUILD_APPS` |
| `MRTK_BUILD_TESTS` | ON | OFF | The test suite. Needs `MRTK_BUILD_APPS`; standalone only |
| `MRTK_BUILD_DOCS` | ON | OFF | The `mrtk_doc` Doxygen target, when Doxygen is found (`doc` too, standalone) |
| `MRTK_BUILD_UTILS` | OFF | OFF | The tools under `util/` (`-DBUILD_UTILS=ON` still works standalone) |
| `MRTK_INSTALL` | ON | OFF | The install rules: `mrtk` (Runtime) and the library package (Development) |
| `MRTK_USE_LAPACK` | ON | OFF | An external BLAS/LAPACK for the matrix operations; OFF: internal |
| `MRTK_DETERMINISTIC_BLAS` | OFF | OFF | Single-threaded OpenBLAS; needs `MRTK_USE_LAPACK=ON` |

*Standalone* is MRTKLIB configured on its own; *embedded* is MRTKLIB added by another project. The column is the default; set an option before `add_subdirectory` or `FetchContent_MakeAvailable` (`set(MRTK_USE_LAPACK ON)`) or on the command line to change it. The `library` preset is standalone with `MRTK_BUILD_APPS`, `MRTK_BUILD_TESTS`, `MRTK_BUILD_DOCS` and `MRTK_USE_LAPACK` OFF.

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

With `MRTK_USE_LAPACK=ON`, MRTKLIB calls `find_package(LAPACK)` in its own directory, as a standalone build does. The `BLA_*` variables of the enclosing project (`BLA_VENDOR`, `BLA_STATIC`) apply to that search, as do the library locations that a BLAS/LAPACK search of the enclosing project left in the cache; MRTKLIB does not change them. MRTKLIB links what that search found, through a target of its own: a `LAPACK::LAPACK` or `BLAS::BLAS` the enclosing project already has is not linked in its place. MRTKLIB requires an LP64 BLAS/LAPACK (32-bit integers); a `BLA_SIZEOF_INTEGER` other than 4 is an error with this option, and without it MRTKLIB ignores the variable.

`MRTK_DETERMINISTIC_BLAS=ON` (with `MRTK_USE_LAPACK=ON`) requires OpenBLAS and sets it to one thread when the program starts (`openblas_set_num_threads(1)`, from a constructor in `mrtk_mat.c`). That setting belongs to the process: the program's own calls into the same OpenBLAS also run on one thread, and a later `openblas_set_num_threads()` of the program also changes the thread count of MRTKLIB and with it the reproducibility.

The backend is chosen when `mrtklib` is built and is part of the library; the program that links it cannot switch it afterwards, and `find_package(mrtklib)` cannot either.

An installed package records which BLAS/LAPACK the library was built with by name, not by path, and `find_package(mrtklib)` looks it up again on the machine that uses the package:

| Built with | Found again as | Notes |
|------------|----------------|-------|
| internal (`MRTK_USE_LAPACK=OFF`) | nothing | No BLAS/LAPACK dependency at all |
| Apple Accelerate | `-framework Accelerate` | |
| OpenBLAS (shared) | `find_library(openblas)` | `MRTKLIB_openblas_LIBRARY`; with `MRTK_DETERMINISTIC_BLAS` the package needs OpenBLAS |
| LAPACK and BLAS of a Linux distribution (shared) | `find_library(lapack)`, `find_library(blas)` | `MRTKLIB_lapack_LIBRARY`, `MRTKLIB_blas_LIBRARY` |

When a library is not found, `find_package` fails and names the cache variable to set; adding the prefix of the library to `CMAKE_PREFIX_PATH` also works (for Homebrew's OpenBLAS, `$(brew --prefix openblas)`). The package does not run `FindBLAS` or `FindLAPACK`: the project's `BLA_*` variables, `LAPACK::LAPACK` and `BLAS::BLAS` are neither used nor changed, and a project may link another BLAS for its own code.

MRTKLIB needs the LP64 interface (32-bit integers, #108). A library name says little about that: some distributions install a 64-bit-integer (ILP64) build under the same name as the LP64 one. The known ILP64 names (`openblas64`, `openblas64_`, `blas64`, `mkl_intel_ilp64`, ...) are refused, and both the MRTKLIB build that generates the package and `find_package(mrtklib)` build and run a small program against the libraries: it calls `idamax_` (BLAS) and `dgetrf_` (LAPACK) with arguments that an ILP64 library reads differently, so that a LAPACK and a BLAS found as two libraries are each checked, and for OpenBLAS it also checks `openblas_get_config()` for `USE64BITINT` and links `openblas_set_num_threads`. A library found to be ILP64 stops the build or makes `find_package` fail. A program that gives no result (a LAPACK may stop the program when it reports the invalid argument an ILP64 build reads) counts as not checked: the build then generates no package, and `find_package` fails. The program is not run when cross-compiling, on a big-endian machine or without a C or C++ compiler enabled; the libraries are then not checked.

Other BLAS/LAPACK builds (static OpenBLAS as in the release binaries, Intel MKL, FlexiBLAS, other frameworks) still build and link MRTKLIB as before, but no package is generated for them: configuring says so with a warning, and `cmake --install` installs the application only. Build the library package with `MRTK_USE_LAPACK=OFF` (the `library` preset) or one of the backends above.

## Numerical reproducibility

With the internal routines, or with single-threaded OpenBLAS, a given build of the library gives the same results from run to run. Across CPUs, compilers, compiler versions or optimisation flags, results can differ in the last bits, and a marginal ambiguity-resolution decision can then go the other way; bit-identical results across such changes are not guaranteed. A threaded BLAS (Accelerate, multi-threaded OpenBLAS) can differ from run to run.

## Struct layout and versions

`NFREQ`, `NEXOBS`, `MAXOBS` and the system switches `ENAGLO`, `ENAGAL`, `ENAQZS`, `ENACMP`, `ENAIRN` and `ENALEO` change the size and layout of the public structs. `mrtklib::mrtklib` passes on the values the library was built with, and also `MRTK_USE_BUILD_CONFIG=1`: with it, `mrtk_foundation.h` compares these macros with the build-time values in the generated header `mrtklib/mrtk_build_config.h` and stops the compilation with `#error` on a difference. Do not define these macros in the program. `OBS_100HZ` and `MAXFREQ` change no struct and are not checked; they change only the program's own use of `DTTOL` and `MAXFREQ`, not the library.

A compilation that does not go through CMake defines no `MRTK_USE_BUILD_CONFIG` and is not checked; it must define the same values as the library build by hand.

MRTKLIB is at version 0.x and keeps no ABI compatibility between releases: public structs change size from one release to the next (the [changelog](https://github.com/h-shiono/MRTKLIB/blob/main/CHANGELOG.md) marks these changes). Rebuild the program whenever MRTKLIB is updated. An installed package accepts only a request for its own version (`find_package(mrtklib X.Y.Z EXACT)`), but the version number changes only at a release: two builds of the development branch carry the same number and can still differ in their structs. Rebuild the program after every update of the library, installed or not.

## Names the headers define

The headers come from RTKLIB and use its names. A program that includes them gets:

- About 580 macros, among them `PI`, `D2R`, `R2D`, `CLIGHT`, `AU`, `OMGE`, `RE_WGS84` and the `SYS_*`, `CODE_*`, `STRFMT_*`, `PMODE_*` families. The constants of `mrtk_const.h` are defined only when not defined already, so a program that defines `PI` (or another of them) first keeps its own value, and both definitions should agree.
- Functions without a prefix, such as `mat()`, `zeros()`, `filter()`, `solve()`, `lambda()`, `trace()`, `satpos()` and `readrnx()`, and the `toml_*` functions of the bundled TOML parser.

`MIN`, `MAX` and `SQR` are not in the public headers. Another RTKLIB-derived library, or another copy of the tomlc99 parser, in the same program gives duplicate symbols at link time; `include/mrtklib/rtklib.h` also uses the include guard `RTKLIB_H` of RTKLIB's own `rtklib.h`.

## WebAssembly

Under Emscripten the library passes on only `-sUSE_ZLIB=1`, and no library package is installed: a WebAssembly program brings MRTKLIB in with `add_subdirectory` or `FetchContent`. The memory and runtime settings of the `mrtk` application (initial memory, stack size, `NODERAWFS`) are not passed on; a program that links `mrtklib` sets its own. The static data of the library needs about 63 MB when all of it is linked.
