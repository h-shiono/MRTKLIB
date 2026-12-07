// Example Web Worker that runs one mrtk command on files the user picked.
//
// Message in:  { files: File[], args: string[], mode: 'memfs' | 'workerfs' }
// Messages out: { type: 'log', s } for each line mrtk prints, then
//               { type: 'done', rc, outputs: { name: Uint8Array } }
//
// The input files appear under /in/<file name>, the working directory is
// /out, and every file mrtk writes there is returned. A module instance runs
// main() once, so start a new worker for every run.
//
// mode 'memfs' (default) copies the files into memory first: fast, but the
// files are held in JavaScript memory while the run lasts. 'workerfs' reads
// them in place without copying, which suits files of hundreds of MB but is
// several times slower to read.
importScripts('mrtk.js');

onmessage = async (e) => {
  const { files, args, mode = 'memfs' } = e.data;
  try {
    const M = await createMrtk({
      print: (s) => postMessage({ type: 'log', s }),
      printErr: (s) => postMessage({ type: 'log', s }),
    });
    M.FS.mkdir('/in');
    if (mode === 'workerfs') {
      M.FS.mount(M.WORKERFS, { files }, '/in');
    } else {
      for (const f of files) {
        M.FS.writeFile('/in/' + f.name, new Uint8Array(await f.arrayBuffer()));
      }
    }
    M.FS.mkdir('/out');
    M.FS.chdir('/out');
    let rc;
    try {
      rc = M.callMain(args);
    } catch (err) {
      rc = err && err.status !== undefined ? err.status : String(err);
    }
    const outputs = {};
    for (const name of M.FS.readdir('/out')) {
      if (name !== '.' && name !== '..') outputs[name] = M.FS.readFile('/out/' + name);
    }
    postMessage({ type: 'done', rc, outputs });
  } catch (err) {
    // An exception in an async handler would otherwise vanish silently.
    postMessage({ type: 'log', s: 'worker error: ' + err });
    postMessage({ type: 'done', rc: String(err), outputs: {} });
  }
};
