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
  addRunDependency("game");
  // abort is where every engine failure goes: the console, and Module.onAbort if the page
  // has one.
  load().then(() => removeRunDependency("game"), (error) => abort(String(error)));
});
