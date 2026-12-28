# Running in the browser (experimental)

Each GitHub Release from v0.7.20 on carries `mrtk-<version>-wasm.tar.gz`: the `mrtk` command line compiled to WebAssembly. It runs `mrtk post` inside a web page, on any operating system, without installing anything, and the data never leaves the computer.

This is experimental. The archive is a building block for a web page, not a finished application: it holds the program (`mrtk.js`, `mrtk.wasm`), an example Web Worker (`worker.js`) and a minimal example page (`index.html`).

## Trying it

1. Download `mrtk-<version>-wasm.tar.gz` from the [Releases page](https://github.com/h-shiono/MRTKLIB/releases) and unpack it.
2. Serve the directory over HTTP. A page opened from `file://` cannot start a worker:

    ```bash
    cd mrtk-<version>-wasm
    python3 -m http.server 8000
    ```

3. Open <http://localhost:8000/>, pick the input files and the configuration file, and edit the command line.

The picked files are available to `mrtk` as `/in/<file name>`. Paths inside the configuration file, such as `receiver_atx`, `cssr_grid` or `ocean_loading`, must use `/in/` too:

```toml
receiver_atx = "/in/igs20.atx"
```

Output files written to the working directory are offered for download.

## Using it from your own page

`mrtk.js` defines `createMrtk()`, which returns a module instance. In a worker, mount or copy the files, then call `main()` with the arguments as on the command line. `worker.js` in the archive does exactly that:

```js
importScripts('mrtk.js');
const M = await createMrtk({ print: console.log, printErr: console.log });
M.FS.mkdir('/in');
M.FS.mount(M.WORKERFS, { files }, '/in');   // or copy them with M.FS.writeFile()
M.FS.mkdir('/out');
M.FS.chdir('/out');
const rc = M.callMain(['post', '-k', '/in/rnx2rtkp.toml', '-o', 'out.pos', /* inputs */]);
const pos = M.FS.readFile('/out/out.pos');
```

A module instance runs `main()` once: start a new worker for each run.

Copying the files into memory (`FS.writeFile`) is the fast path. Mounting them with WORKERFS reads them in place without copying, which suits files of hundreds of MB, but reads several times more slowly.

## Limits

| Topic | Limit |
|---|---|
| Subcommands | `post` is validated. The other file-based subcommands are built in but not validated. `run`, `relay` and `cssr2rtcm3` need sockets, serial ports and threads and do not work; `run` with a console port does not return. |
| Results | Validated on MADOCA-PPP (PPP, PPP-AR, with and without L6D ionosphere) and CLAS PPP-RTK (one and two channels): the solution status matched the native build without LAPACK epoch by epoch, and positions agreed within about 1 mm. |
| Speed | Matrix computations use the internal solver, not LAPACK. One hour of CLAS PPP-RTK at 1 Hz takes about 8 s on an Apple Silicon Mac, about 2× the native binary; MADOCA-PPP PPP-AR about 9×. |
| Memory | WebAssembly has at most 4 GB. One hour of 1 Hz data needs about 260 MB. `post` keeps the observations of the whole processed period in memory: a full day at 1 Hz does not fit above about 48 satellites on average. Process long 1 Hz files in pieces (`-ts` / `-te`) or at a lower rate (`-ti`). |
| Compressed input | `.gz` is inflated in process. `memfs` can write the result beside the input. `workerfs` mounts `/in` read-only, so the inflated file is written in the working directory `/out`. `.Z`, `.zip`, Hatanaka `.crx` and `.tar` still need external commands and are not available in the browser. |
| Browsers | Tested with Chrome on macOS. |

Background, measurements and the follow-up work: [#709](https://github.com/h-shiono/MRTKLIB/issues/709).
