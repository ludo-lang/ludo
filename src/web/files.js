// Part of the web runner, by --pre-js: fetches the game's files into its file system before
// main, so that the driver reads them there as it does from a disk. The package's
// layout is tools/package-web.py's.
Module["preRun"] = [].concat(Module["preRun"] ?? [], () => {
  const fetched = async (url) => {
    const response = await fetch(url);
    if (!response.ok) throw new Error(`${url}: ${response.status} ${response.statusText}`);
    return response;
  };
  const load = async () => {
    const { entry, files } = await (await fetched("game.json")).json();
    await Promise.all(files.map(async (name) => {
      const url = "game/" + name.split("/").map(encodeURIComponent).join("/");
      const bytes = await (await fetched(url)).arrayBuffer();
      const path = "/game/" + name;
      FS.mkdirTree(path.slice(0, path.lastIndexOf("/")));
      FS.writeFile(path, new Uint8Array(bytes));
    }));
    document.title = entry.replace(/^.*\/|\.ludo$/g, "");
    Module["arguments"].push("/game/" + entry);
  };
  // Saves (ADR-0069 3). SDL mounts them, loads them before main and stores each change. All
  // pages of a site share its storage, and a sync deletes the files its page does not have, so
  // every address has a database of its own.
  const address = new URL(".", location.href).pathname;
  IDBFS.indexedDB = () => ({
    open: (name, version) => indexedDB.open(`${name}:${address}`, version),
  });
  // Neither SDL nor IDBFS tells the program that a sync failed, so the first reason is kept
  // for platform/storage.c. And nothing is stored before a load has succeeded, because a sync
  // deletes the saves that the page does not have: all of them after a load that failed, and
  // during one those that are still to come. Loading is itself a change that IDBFS stores.
  const sync = IDBFS.syncfs;
  let loaded = false;
  IDBFS.syncfs = (mount, load, done) => {
    if (!load && !loaded) return done(null);
    sync(mount, load, (error) => {
      if (error) {
        Module["storageFailure"] ??= String(error);
      } else {
        loaded = true;
      }
      done(null); // SDL would log it, and then start the program all the same
    });
  };
  addRunDependency("game");
  // abort is where every web runner failure goes: the console, and Module.onAbort if the page
  // has one.
  load().then(() => removeRunDependency("game"), (error) => abort(String(error)));
});
