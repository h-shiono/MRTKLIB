MRTKLIB for the browser (WebAssembly) — experimental
====================================================

mrtk.js and mrtk.wasm are the mrtk command line compiled to WebAssembly. They
run in a Web Worker: the user's files stay on their computer.

  mrtk.js, mrtk.wasm   the program (a module factory, createMrtk)
  worker.js            example worker: runs one command on the picked files
  index.html           example page using worker.js

To try it, serve this directory over HTTP (a page opened from file:// cannot
start a worker), for example

  python3 -m http.server 8000

and open http://localhost:8000/. The picked files are available as
/in/<file name>, so the paths inside a configuration file (antenna, grid,
ocean loading, ...) must point to /in/ too. Output files are offered for
download.

Status and limits
-----------------

- Experimental. Validated with `mrtk post` for MADOCA-PPP (PPP, PPP-AR, with
  and without L6D ionosphere) and CLAS PPP-RTK (one and two channels): the
  solution status matched the native build epoch by epoch, positions agreed
  within about 1 mm. The other file-based subcommands are built in but were
  not validated.
- `run`, `relay` and `cssr2rtcm3` need sockets, serial ports and threads and
  do not work here. `run` with a console port does not return; do not use it.
- Compressed input (.gz, .Z, .zip, Hatanaka .crx, .tar) is not supported:
  decompress first. A compressed file is reported as missing data.
- Matrix computations use the internal solver, not LAPACK: PPP-AR runs about
  as fast as a native build without LAPACK, and several times slower than
  the native binaries.
- Memory: wasm32 has at most 4 GB. One hour of 1 Hz data needs about 260 MB.
  `post` keeps all observations of the processed period in memory: a full
  day at 1 Hz does not fit above about 48 satellites on average. Process
  long 1 Hz files in pieces (-ts / -te) or at a lower rate (-ti).
- worker.js copies the files into memory by default. For very large files
  use its 'workerfs' mode, which reads in place but more slowly.

Documentation: https://h-shiono.github.io/MRTKLIB/

Licence: LICENSE (MRTKLIB) and THIRD_PARTY_NOTICES.txt (code compiled into
mrtk.wasm and mrtk.js).
