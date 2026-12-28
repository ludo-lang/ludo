// Run a WebAssembly (WASI) program under Node as if it were a native one: its
// arguments, output and exit status, with the current directory readable, so a
// test finds the files it names. `make wasm-check` runs the C tests with it.
//
//   node --no-warnings tools/run-wasm.mjs PROGRAM [ARGUMENT...]
//
// --no-warnings because Node calls its WASI experimental on every run.
import { readFile } from "node:fs/promises";
import { setFlagsFromString } from "node:v8";
import { WASI } from "node:wasi";

const args = process.argv.slice(2);
if (args.length === 0) {
  console.error("usage: run-wasm.mjs PROGRAM [ARGUMENT...]");
  process.exit(2);
}
// Node 22 crashes when V8 collects garbage inside a WASI call that compiled code made the fast way,
// which a program that opens many files brings about (seen in test_recordings).
setFlagsFromString("--no-turbo-fast-api-calls");
const wasi = new WASI({ version: "preview1", args, preopens: { ".": process.cwd() } });
const module = await WebAssembly.compile(await readFile(args[0]));
const instance = await WebAssembly.instantiate(module, wasi.getImportObject());
// A trap is thrown from here, and an uncaught error is exit status 1.
process.exitCode = wasi.start(instance);
