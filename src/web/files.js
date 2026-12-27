// Part of the engine, by --pre-js: fetches the game's files into the engine's file system
// before main, so that the driver reads them there as it does from a disk. The package's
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
  // for platform/storage.c. After a load that failed nothing is synced: that would delete
  // the saves the page could not see.
  const sync = IDBFS.syncfs;
  let unread = false;
  IDBFS.syncfs = (mount, load, done) => {
    if (unread) return done(null);
    sync(mount, load, (error) => {
      if (error) {
        Module["storageFailure"] ??= String(error);
        unread = load;
      }
      done(null); // SDL would log it, and then start the program all the same
    });
  };
  addRunDependency("game");
  // abort is where every engine failure goes: the console, and Module.onAbort if the page
  // has one.
  load().then(() => removeRunDependency("game"), (error) => abort(String(error)));
});
