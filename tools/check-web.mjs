// Play built games in headless Chromium, as a player opens them (#227): the folder
// `make play-web` writes, from a plain static server. It looks at what a player would
// see, the picture and the console, and never inside the engine.
//
//   node tools/check-web.mjs WEB     WEB is where `make play-web` puts its folders
//
// `make web-check` runs it. It needs Playwright and its Chromium, and MAKE in the
// environment if that is not `make`.
//
// WHAT THIS CANNOT CHECK
//
// That the game is good to play, that a real pad works, or another browser. The speed is not
// checked either: Chromium draws in software here, and a shared machine can be slow.
import { execFileSync } from "node:child_process";
import { createServer } from "node:http";
import { createRequire } from "node:module";
import { cp, mkdtemp, mkdir, readFile, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { fileURLToPath } from "node:url";

// require, not import: only require looks in NODE_PATH.
const { chromium } = createRequire(import.meta.url)("playwright");

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const INVADERS = path.join(ROOT, "examples/invaders/invaders.ludo");
const WAIT = 20_000;

// The Invaders' own colours, and where they are on the 1280 by 720 canvas.
const BLACK = [0, 0, 0];
const SPACE = [8, 8, 20]; // the game's background, which is not the bars' black
const TITLE = { at: [350, 175], colour: [150, 255, 130] };
const SHIELD = { at: [210, 580], colour: [90, 230, 120] };
const BEST = { from: [540, 14], to: [740, 44], colour: [255, 255, 255] }; // "BEST 0"

let failures = 0;

function check(holds, what, shown = "") {
  if (!holds) {
    failures++;
    console.error(`check-web: ${what}\n${shown}`);
  }
}

// ---- The site ----------------------------------------------------------------------

const TYPES = {
  ".html": "text/html",
  ".js": "text/javascript",
  ".json": "application/json",
  ".wasm": "application/wasm",
};

// A page someone put the invaders in, longer than the tab. It is not in the folder.
const EMBED = `<!doctype html><title>embed</title>
<body style="margin:0;height:5000px"><iframe src="/invaders/" width="640" height="360"
style="border:0;display:block"></iframe></body>`;

// Files and nothing else: no header but the type.
async function serve(folder) {
  const server = createServer(async (request, response) => {
    let name = decodeURIComponent(new URL(request.url, "http://site").pathname);
    if (name.endsWith("/")) name += "index.html";
    if (name === "/embed.html") {
      response.writeHead(200, { "content-type": "text/html" }).end(EMBED);
      return;
    }
    try {
      const bytes = await readFile(path.join(folder, name));
      const type = TYPES[path.extname(name)] ?? "application/octet-stream";
      response.writeHead(200, { "content-type": type }).end(bytes);
    } catch {
      response.writeHead(404).end();
    }
  });
  await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
  return { origin: `http://127.0.0.1:${server.address().port}`, close: () => server.close() };
}

// ---- One visit ---------------------------------------------------------------------

class Site {
  constructor(browser, origin, folder, scratch) {
    Object.assign(this, { browser, origin, folder, scratch });
  }

  // `make play-web`, as an author runs it. Returns the game's address below the origin.
  build(entry) {
    execFileSync(process.env.MAKE || "make", ["play-web", `GAME=${entry}`], {
      cwd: ROOT,
      stdio: ["ignore", "ignore", "inherit"],
    });
    return `/${encodeURIComponent(path.basename(entry, ".ludo"))}/`;
  }

  async program(name, source) {
    const folder = path.join(this.scratch, name);
    await mkdir(folder, { recursive: true });
    const entry = path.join(folder, `${name}.ludo`);
    await writeFile(entry, source);
    return entry;
  }

  // A new visitor, with nothing stored. Everything the page says is in lines and errors.
  // options are Playwright's for a context; script is run in the page before its own.
  async visit(address, options = {}, script = () => {}) {
    const context = await this.browser.newContext({ viewport: { width: 1280, height: 720 }, ...options });
    await context.addInitScript(script);
    const page = await context.newPage();
    const visit = new Visit(context, page);
    await page.goto(this.origin + address);
    return visit;
  }
}

class Visit {
  constructor(context, page) {
    Object.assign(this, { context, page, lines: [], errors: [] });
    page.on("console", (message) => {
      (message.type() === "error" ? this.errors : this.lines).push(message.text());
    });
    page.on("pageerror", (error) => this.errors.push(String(error)));
  }

  // What is on the screen: at(x, y) is a pixel's colour.
  async picture() {
    const png = (await this.page.screenshot()).toString("base64");
    const reader = await this.context.newPage(); // about:blank, so the game is not disturbed
    const { width, encoded } = await reader.evaluate(async (data) => {
      const bitmap = await createImageBitmap(await (await fetch(`data:image/png;base64,${data}`)).blob());
      const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
      const context = canvas.getContext("2d");
      context.drawImage(bitmap, 0, 0);
      const { data: bytes } = context.getImageData(0, 0, bitmap.width, bitmap.height);
      let text = "";
      for (let i = 0; i < bytes.length; i += 0x8000) {
        text += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
      }
      return { width: bitmap.width, encoded: btoa(text) };
    }, png);
    await reader.close();
    const bytes = Buffer.from(encoded, "base64");
    return { bytes, at: (x, y) => [...bytes.subarray((y * width + x) * 4, (y * width + x) * 4 + 3)] };
  }

  // Looks until holds(picture), and gives the last picture either way.
  async until(holds) {
    const end = Date.now() + WAIT;
    let picture = await this.picture();
    while (!holds(picture) && Date.now() < end) {
      await sleep(50);
      picture = await this.picture();
    }
    return picture;
  }

  async heard(line) {
    const end = Date.now() + WAIT;
    while (!this.lines.includes(line) && Date.now() < end) await sleep(20);
    return this.lines.includes(line);
  }

  // The errors that hold this text, once there is one.
  async reported(text) {
    const end = Date.now() + WAIT;
    const found = () => this.errors.filter((error) => error.includes(text));
    while (found().length === 0 && Date.now() < end) await sleep(20);
    return found();
  }

  // The page again, or another of the site, in the same browser with what it has stored.
  async again(address = new URL(this.page.url()).pathname) {
    this.lines.length = this.errors.length = 0;
    await this.page.goto(new URL(address, this.page.url()).href);
  }

  noError(what) {
    check(this.errors.length === 0, `${what}: an error in the console`, this.errors.join("\n"));
  }

  close() {
    return this.context.close();
  }
}

const same = (a, b) => a.every((value, i) => value === b[i]);
const shows = (picture, { at, colour }) => same(picture.at(...at), colour);

// ---- The cases ---------------------------------------------------------------------

async function invadersPlays(site) {
  const visit = await site.visit(site.build(INVADERS));
  const title = await visit.until((picture) => shows(picture, TITLE));
  check(shows(title, TITLE), "the invaders' title is not on the screen", visit.errors.join("\n"));
  const later = await visit.until((picture) => !picture.bytes.equals(title.bytes));
  check(!later.bytes.equals(title.bytes), "the picture does not change");
  check(!shows(title, SHIELD), "the game began by itself");
  await visit.page.keyboard.press("z");
  const game = await visit.until((picture) => shows(picture, SHIELD));
  check(shows(game, SHIELD) && !shows(game, TITLE), "the key did not start the game");
  visit.noError("invaders");
  await visit.close();
}

// A pad that is not there: Chromium shows the page none, so the page is given one.
async function aPadStartsTheGame(site) {
  const visit = await site.visit(site.build(INVADERS), {}, () => {
    const button = (pressed) => ({ pressed, touched: pressed, value: pressed ? 1 : 0 });
    window.pad = {
      id: "made up (STANDARD GAMEPAD Vendor: 045e Product: 028e)", index: 0, connected: true,
      mapping: "standard", timestamp: 1, axes: [0, 0, 0, 0],
      buttons: Array.from({ length: 17 }, () => button(false)),
    };
    navigator.getGamepads = () => [window.pad];
    window.press = () => {
      window.pad.buttons[0] = button(true);
      window.pad.timestamp++;
    };
  });
  await visit.until((picture) => shows(picture, TITLE));
  await visit.page.evaluate(() => {
    window.dispatchEvent(Object.assign(new Event("gamepadconnected"), { gamepad: window.pad }));
  });
  await sleep(300);
  await visit.page.evaluate(() => window.press());
  const game = await visit.until((picture) => shows(picture, SHIELD));
  check(shows(game, SHIELD), "the pad's south button did not start the game");
  visit.noError("a pad");
  await visit.close();
}

// The whole canvas at the largest that fits, centred, with black around it (ch5 9.6).
async function thePictureFillsTheTab(site) {
  await fillsTheTab(site, 1);
  await fillsTheTab(site, 2); // a screen with two pixels to each of CSS's
}

async function fillsTheTab(site, ratio) {
  const visit = await site.visit(site.build(INVADERS), { deviceScaleFactor: ratio });
  for (const [width, height] of [[1000, 1000], [1600, 500], [640, 360]]) {
    await visit.page.setViewportSize({ width, height });
    const scale = Math.min(width / 1280, height / 720);
    const left = (width - 1280 * scale) / 2;
    const top = (height - 720 * scale) / 2;
    const spots = [];
    for (const [x, y] of [[4, 100], [1275, 100], [640, 4], [640, 715]]) {
      spots.push([left + x * scale, top + y * scale, SPACE]);
    }
    spots.push([left + TITLE.at[0] * scale, top + TITLE.at[1] * scale, TITLE.colour]);
    if (left > 2) spots.push([left - 3, height / 2, BLACK], [width - left + 3, height / 2, BLACK]);
    if (top > 2) spots.push([width / 2, top - 3, BLACK], [width / 2, height - top + 3, BLACK]);
    const at = (picture, x, y) => picture.at(Math.round(x * ratio), Math.round(y * ratio));
    const wrong = (picture) => spots.filter(([x, y, colour]) => !same(at(picture, x, y), colour));
    const picture = await visit.until((seen) => wrong(seen).length === 0);
    check(wrong(picture).length === 0, `the picture does not fit a tab of ${width} by ${height} at ${ratio}x`,
          wrong(picture).map(([x, y, colour]) => `${x},${y}: ${at(picture, x, y)}, not ${colour}`).join("\n"));
  }
  // The page is black too, so an alpha that reached it could not be seen (ch6 4.1.5).
  check(await visit.page.evaluate(() => {
    const canvas = document.querySelector("canvas");
    const context = canvas.getContext("webgl") ?? canvas.getContext("webgl2"); // the engine's own
    return context.getContextAttributes().alpha === false;
  }), "the drawing surface is not opaque");
  visit.noError("a resize");
  await visit.close();
}

// In a frame of a page that is longer than the tab, where an unhandled key scrolls that page.
async function keysDoNotScrollThePage(site) {
  site.build(INVADERS);
  const visit = await site.visit("/embed.html");
  const { page } = visit;
  await visit.until((picture) => same(picture.at(320, 4), SPACE));
  await page.mouse.click(320, 100); // into the game
  for (const key of ["Space", "ArrowDown", "ArrowRight", "ArrowUp", "ArrowDown"]) {
    await page.keyboard.press(key);
  }
  await sleep(300);
  const scrolled = () => page.evaluate(() => scrollY);
  check((await scrolled()) === 0, "a key of the game scrolled the page around it");
  await page.mouse.click(320, 700); // and out of it, where the same key does scroll
  await page.keyboard.press("ArrowDown");
  await page.waitForFunction(() => scrollY > 0, null, { timeout: WAIT })
    .catch(() => check(false, "the page around the game cannot scroll, so this shows nothing"));
  visit.noError("in a frame");
  await visit.close();
}

// A press reaches the program for the turn after it, also when it is over before that turn.
// The browser keeps its own shortcuts: F11 is not the game's to take, but it may see it.
async function theProgramReadsTheKeyboard(site) {
  const address = site.build(await site.program("keys",
    "frame(screen: !Target, scratch: !Scratch)\n" +
    '  $.print("shot") if $.input.button_pressed($.input.Button.one)\n' +
    '  $.print("left") if $.input.key_pressed($.input.Key.left)\n' +
    '  $.print("f11") if $.input.key_pressed($.input.Key.f11)\nend\n' ));
  const visit = await site.visit(address);
  await visit.page.waitForFunction(() => document.querySelector("canvas").width > 300);
  const press = (code, key) => visit.page.evaluate(([code, key]) => {
    const event = (type) => new KeyboardEvent(type, { code, key, bubbles: true, cancelable: true });
    const down = event("keydown");
    window.dispatchEvent(down);
    window.dispatchEvent(event("keyup"));
    return down.defaultPrevented;
  }, [code, key]);
  await sleep(300);
  check(await press("KeyZ", "z"), "the browser acts on a key of the game");
  check(await visit.heard("shot"), "a key pressed and released between two turns was lost");
  check(await press("ArrowLeft", "ArrowLeft"), "the browser acts on an arrow key");
  check(await visit.heard("left"), "the arrow key was lost");
  check(!(await press("F11", "F11")), "the page takes F11 from the browser");
  check(await visit.heard("f11"), "the program did not see F11");
  visit.noError("the keyboard");
  await visit.close();
}

async function printingReachesTheConsole(site) {
  const address = site.build(await site.program("hello", '$.print("hello, tab")\n'));
  const visit = await site.visit(address);
  check(await visit.heard("hello, tab"), "$.print is not in the console",
        [...visit.lines, ...visit.errors].join("\n"));
  visit.noError("$.print");
  await visit.close();
}

// The pixels of the best score, in its own colour: two that are equal are the same number.
function bestShown(picture) {
  const { from, to, colour } = BEST;
  let shown = "";
  for (let y = from[1]; y < to[1]; y++) {
    for (let x = from[0]; x < to[0]; x++) shown += same(picture.at(x, y), colour) ? "#" : ".";
    shown += "\n";
  }
  return shown;
}

async function theBestScoreIsThereAfterAReload(site) {
  const visit = await site.visit(site.build(INVADERS));
  const none = bestShown(await visit.until((picture) => shows(picture, TITLE)));
  check(none.includes("#"), "the best score is not on the screen");
  await visit.page.keyboard.press("z");
  const scored = await visit.until((picture) => {
    void visit.page.keyboard.press("z"); // another shot
    return bestShown(picture) !== none;
  });
  check(bestShown(scored) !== none, "no shot hit anything, so this shows nothing");
  await sleep(2000); // the shots still in the air
  const best = bestShown(await visit.picture());
  await visit.again();
  const title = await visit.until((picture) => shows(picture, TITLE));
  check(bestShown(title) === best, "the best score is gone after a reload", bestShown(title));
  visit.noError("a reload");
  await visit.close();
}

// One entry file name and one slot name, at two addresses of one site. The program has no
// frame, and reads and writes at its top level.
async function twoAddressesKeepTheirSavesApart(site) {
  const address = site.build(await site.program("visits",
    "extern storage save\n" +
    "match $.storage.read(save) do\n" +
    '  none then\n    $.print("new here")\n  end\n' +
    '  some(was) then\n    $.print("back again")\n  end\nend\n' +
    '_ = $.storage.write(save, "x")\n'));
  const other = "/elsewhere/";
  await cp(path.join(site.folder, address), path.join(site.folder, other), { recursive: true });
  const visit = await site.visit(address);
  check(await visit.heard("new here"), "a first visit found a save", visit.lines.join("\n"));
  await sleep(500); // the browser writes a save after the turn it was made in
  await visit.again(other);
  check(await visit.heard("new here"), "a game sees the saves of another", visit.lines.join("\n"));
  await sleep(500);
  for (const back of [address, `${address}index.html`, other]) {
    await visit.again(back);
    check(await visit.heard("back again"), `the save is gone at ${back}`, visit.lines.join("\n"));
  }
  visit.noError("two addresses");
  await visit.close();
}

// Written in the very frame that faults, and by a program whose top level reads it.
async function aFaultKeepsTheSave(site) {
  const address = site.build(await site.program("fault",
    "extern storage save\nfn pick(xs: []i32, i: usize) -> i32\n  xs[i]\nend\n" +
    "was: ?[]u8 = $.storage.read(save)\n" +
    'match was do\n  none then\n    $.print("nothing yet")\n  end\n' +
    "  some(bytes) then\n    $.print(bytes)\n  end\nend\n" +
    "frame(screen: !Target, scratch: !Scratch)\n" +
    '  $.storage.write(save, "kept") rescue return\n' +
    "  one: [1]i32 = { 1 }\n  _ = pick(one, 1)\nend\n"));
  const visit = await site.visit(address);
  check(await visit.heard("nothing yet"), "a first visit found a save", visit.errors.join("\n"));
  await visit.reported("out-of-bounds");
  await sleep(500);
  await visit.again();
  check(await visit.heard("kept"), "the fault lost the save", [...visit.lines, ...visit.errors].join("\n"));
  await visit.close();
}

// Refused before the program starts, as a browser that blocks a site's data does, or only
// once it saves, as a full disk does.
async function refusedStorageIsOneWarning(site) {
  const address = site.build(await site.program("refused",
    "extern storage save\npersist turns: !u8 = 0\n" +
    'match $.storage.read(save) do\n  none then\n    $.print("nothing yet")\n  end\n' +
    "  some(was) then\n    _ = was\n  end\nend\n" +
    "frame(screen: !Target, scratch: !Scratch)\n" +
    "  turns! = (turns + 1) % 200\n  bytes: [1]u8 = { turns }\n" +
    '  $.storage.write(save, bytes) rescue return\n  $.print("played") if turns == 60\nend\n'));
  const refusals = {
    "at the start": () => {
      IDBFactory.prototype.open = () => {
        throw new DOMException("made up: not allowed", "SecurityError");
      };
    },
    "at a save": () => {
      IDBObjectStore.prototype.put = () => {
        throw new DOMException("made up: not allowed", "QuotaExceededError");
      };
    },
  };
  for (const [when, refuse] of Object.entries(refusals)) {
    const visit = await site.visit(address, {}, refuse);
    check(await visit.heard("nothing yet"), `storage refused ${when}: the program did not start`);
    check(await visit.heard("played"), `storage refused ${when}: the program does not go on`);
    await visit.reported("run-storage");
    check(visit.errors.length === 1 && visit.errors[0].includes('"severity":"warning"') &&
          visit.errors[0].includes("made up: not allowed"),
          `storage refused ${when}: not one warning`, visit.errors.join("\n"));
    await visit.close();
  }
}

const CASES = [
  invadersPlays,
  aPadStartsTheGame,
  thePictureFillsTheTab,
  keysDoNotScrollThePage,
  theProgramReadsTheKeyboard,
  printingReachesTheConsole,
  theBestScoreIsThereAfterAReload,
  twoAddressesKeepTheirSavesApart,
  aFaultKeepsTheSave,
  refusedStorageIsOneWarning,
];

// ---- The run ------------------------------------------------------------------------

async function main() {
  if (process.argv.length !== 3) {
    console.error("usage: check-web.mjs WEB");
    return 2;
  }
  const web = path.resolve(process.argv[2]);
  const scratch = await mkdtemp(path.join(tmpdir(), "check-web-"));
  const server = await serve(web);
  const browser = await chromium.launch();
  try {
    const site = new Site(browser, server.origin, web, scratch);
    for (const run of CASES) {
      console.log(`run ${run.name}`);
      await run(site);
    }
  } finally {
    await browser.close();
    server.close();
    await rm(scratch, { recursive: true });
  }
  if (failures !== 0) {
    console.error(`check-web: ${failures} check(s) failed`);
    return 1;
  }
  console.log("ok");
  return 0;
}

process.exitCode = await main();
