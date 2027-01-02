// Play built games in headless Chromium, as a player opens them (#227): the folder
// `make play-web` writes, from a plain static server. It looks at what a player would
// see, the picture and the console, and never inside the web runner.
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
import { existsSync } from "node:fs";
import { createServer } from "node:http";
import { createRequire } from "node:module";
import { copyFile, cp, mkdtemp, mkdir, readFile, rename, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { fileURLToPath } from "node:url";
import { crc32, deflateSync } from "node:zlib";

// require, not import: only require looks in NODE_PATH.
const { chromium } = createRequire(import.meta.url)("playwright");

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const INVADERS = path.join(ROOT, "examples/invaders/invaders.ludo");
const MYPONG = path.join(ROOT, "examples/mypong/mypong.ludo");
const MYPONG_THROUGH = path.join(ROOT, "examples/mypong/play_through.ludo");
const ROOFTOPS = path.join(ROOT, "examples/rooftops/rooftops.ludo");
const POINTER = path.join(ROOT, "examples/pointer/pointer.ludo");
const REFERENCE = path.join(ROOT, "docs/spec/reference/reference.ludo");
const ROCK = path.join(ROOT, "docs/spec/reference/art/rock.png");
const WAIT = 20_000;
const LONG_WAIT = 120_000; // for what takes a good part of WAIT on an idle machine
const PATH_WITHOUT_EMSCRIPTEN = process.env.PATH.split(path.delimiter)
  .filter((folder) => !existsSync(path.join(folder, "emcc"))).join(path.delimiter);

// The Invaders' own colours, and where they are on the 1280 by 720 canvas.
const BLACK = [0, 0, 0];
const SPACE = [8, 8, 20]; // the game's background, which is not the bars' black
const TITLE = { at: [420, 155], colour: [150, 255, 130] }; // the top of its I
const FRAMED_SHIELD = { at: [105, 290], colour: [90, 230, 120] }; // in a frame half the size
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

// A page someone put a game in, longer than the tab. It is not in the folder. The field is its own.
const embed = (game) => `<!doctype html><title>embed</title>
<body style="margin:0;height:5000px"><iframe src="/${game}/" width="640" height="360"
style="border:0;display:block"></iframe><input></body>`;

// Files and nothing else: no header but the type.
async function serve(folder) {
  const server = createServer(async (request, response) => {
    const asked = new URL(request.url, "http://site");
    let name = decodeURIComponent(asked.pathname);
    if (name.endsWith("/")) name += "index.html";
    if (name === "/embed.html") {
      response.writeHead(200, { "content-type": "text/html" }).end(embed(asked.searchParams.get("game") ?? "invaders"));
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

// Headless Chromium has no cursor, and takes it to be at the screen's (0, 0). While a window over
// that point has the pointer lock, it sends one false movement to there after another, and the hand's
// are lost among them. So the window goes one pixel to the right. With a window and a real cursor, as a
// player has, Chromium does not do this. (--window-position does nothing for a headless one.)
async function leaveTheCorner(context, page) {
  const session = await context.newCDPSession(page);
  const { windowId } = await session.send("Browser.getWindowForTarget");
  await session.send("Browser.setWindowBounds", { windowId, bounds: { left: 1 } });
  await session.detach();
}

// ---- One visit ---------------------------------------------------------------------

class Site {
  constructor(browser, web, origin, scratch) {
    Object.assign(this, { browser, web, origin, scratch });
  }

  // `make play-web`, as an author runs it. Returns the game's address below the origin.
  // name is its folder's, if not the entry file's. The web runner is there already, so a build
  // that asked for Emscripten would fail: it is not on the PATH.
  build(entry, name = "") {
    const out = name === "" ? [] : [`WEB_OUT=${path.join(this.web, name)}`];
    execFileSync(process.env.MAKE || "make", ["play-web", `GAME=${entry}`, ...out], {
      cwd: ROOT,
      env: { ...process.env, PATH: PATH_WITHOUT_EMSCRIPTEN },
      stdio: ["ignore", "ignore", "inherit"],
    });
    return `/${encodeURIComponent(name || path.basename(entry, ".ludo"))}/`;
  }

  async program(name, source) {
    const folder = path.join(this.scratch, name);
    await mkdir(folder, { recursive: true });
    const entry = path.join(folder, `${name}.ludo`);
    await writeFile(entry, source);
    return entry;
  }

  // A new visitor, with nothing stored. Everything the page says is in lines and
  // errors, and what it threw is in exceptions as well. options are Playwright's
  // for a context; script is run in the page before its own.
  async visit(address, options = {}, script = () => {}) {
    const context = await this.browser.newContext({ viewport: { width: 1280, height: 720 }, ...options });
    await context.addInitScript(script);
    const page = await context.newPage();
    await leaveTheCorner(context, page);
    const visit = new Visit(context, page);
    await page.goto(this.origin + address);
    return visit;
  }

  // A visit that has clicked to play.
  async play(address, options, script) {
    const visit = await this.visit(address, options, script);
    await visit.play();
    return visit;
  }
}

class Visit {
  constructor(context, page) {
    Object.assign(this, { context, page, lines: [], errors: [], exceptions: [] });
    page.on("console", (message) => {
      (message.type() === "error" ? this.errors : this.lines).push(message.text());
    });
    page.on("pageerror", (error) => {
      this.errors.push(String(error));
      this.exceptions.push(String(error));
    });
  }

  // The click, once the page offers it. where is the page or a frame of it.
  play(where = this.page) {
    return where.getByRole("button", { name: "Click to play" }).click({ timeout: WAIT })
      .catch((error) => check(false, "there is nothing to click to play", String(error)));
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

  async heard(line, within = WAIT) {
    const end = Date.now() + within;
    while (!this.lines.includes(line) && Date.now() < end) await sleep(20);
    return this.lines.includes(line);
  }

  // What the page says stopped the program, as its text.
  stopped() {
    return this.page.getByRole("alert").innerText({ timeout: WAIT })
      .catch(() => "nothing: there is no message on the page");
  }

  // The errors that hold this text, once there is one.
  async reported(text) {
    const end = Date.now() + WAIT;
    const found = () => this.errors.filter((error) => error.includes(text));
    while (found().length === 0 && Date.now() < end) await sleep(20);
    return found();
  }

  // The page again, or another of the site, in the same browser with what it has stored.
  // It is a new page, so it is clicked to play too.
  async again(address = new URL(this.page.url()).pathname) {
    this.lines.length = this.errors.length = this.exceptions.length = 0;
    await this.page.goto(new URL(address, this.page.url()).href);
    await this.play();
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

// The page offers the click only when all is loaded, so a program that did not wait would
// have printed by then.
async function nothingRunsBeforeTheClick(site) {
  const address = site.build(await site.program("click", '$.print("ran")\n'));
  const visit = await site.visit(address);
  await visit.page.getByRole("button", { name: "Click to play" }).waitFor({ timeout: WAIT })
    .catch(() => check(false, "the page does not say to click"));
  await sleep(500);
  check(visit.lines.length === 0, "something ran before the click", visit.lines.join("\n"));
  await visit.play();
  check(await visit.heard("ran"), "the click did not start the program");
  check(await visit.page.getByRole("button").count() === 0, "the button is still over the game");
  visit.noError("the click");
  await visit.close();
}

async function invadersPlays(site) {
  const visit = await site.play(site.build(INVADERS));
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

// Rooftops (#323) plays itself: the row is of its roofs far away, right of the cat and under the
// stars, so it changes only as the picture goes by. A jump begins a run, whose score is at the top left.
async function rooftopsPlays(site) {
  const visit = await site.play(site.build(ROOFTOPS));
  const row = (picture) => {
    const colours = [];
    for (let x = 400; x < 1280; x += 4) colours.push(picture.at(x, 500).join());
    return colours.join(" ");
  };
  const roofs = (picture) => row(picture).includes("131,118,156") && row(picture).includes("126,37,83");
  const score = (picture) => {
    for (let y = 24; y < 72; y++) {
      for (let x = 32; x < 56; x++) if (same(picture.at(x, y), [255, 236, 39])) return true;
    }
    return false;
  };
  const first = await visit.until(roofs);
  check(roofs(first), "Rooftops has no roofs far away", visit.errors.join("\n"));
  const moved = (picture) => row(picture) !== row(first);
  check(moved(await visit.until(moved)), "Rooftops stands still");
  check(!score(first), "Rooftops began by itself");
  // Each of its 320 by 180 pixels is a square of four by four, and of one colour (#346).
  const even = ({ at }) => {
    for (let y = 0; y < 720; y++) {
      for (let x = 0; x < 1280; x++) if (!same(at(x, y), at(x - (x % 4), y - (y % 4)))) return false;
    }
    return true;
  };
  check(even(first), "Rooftops has pixels of more than one size");
  await visit.page.keyboard.press("j");
  check(score(await visit.until(score)), "the key did not start a run of Rooftops");
  visit.noError("Rooftops");
  await visit.close();
}

// The title (#281), whose keys go straight to their rows: "2" is a Match of two players. The middle of
// the M is in cyan's colour.
async function onMypongsTitle(visit, ...keys) {
  const logo = (picture) => shows(picture, { at: [298, 170], colour: [0x75, 0xce, 0xc8] });
  check(logo(await visit.until(logo)), "mypong does not open on its title", visit.errors.join("\n"));
  for (const key of keys) {
    await visit.page.keyboard.press(key);
    await sleep(100);
  }
}

// Two players on one keyboard (#275): each Paddle leaves the middle for its own key, winds up for
// its own Fire. The other half of a turned Paddle has a yellow stripe.
async function mypongPlaysWithTwoPlayers(site) {
  const visit = await site.play(site.build(MYPONG));
  const { keyboard } = visit.page;
  const YELLOW = [0xed, 0xf1, 0x71];
  const cyan = (y) => (picture) => shows(picture, { at: [192, y], colour: [0x75, 0xce, 0xc8] });
  const orange = (y) => (picture) => shows(picture, { at: [1088, y], colour: [0xd0, 0x78, 0x3c] });
  const turned = (x, y) => (picture) => {
    for (let i = -20; i <= 20; i++) if (same(picture.at(x + i, y), YELLOW)) return true;
    return false;
  };
  const expect = async (holds, what) => check(holds(await visit.until(holds)), what, visit.errors.join("\n"));
  await onMypongsTitle(visit, "2");
  await expect((picture) => cyan(360)(picture) && orange(360)(picture), "mypong's Paddles do not arrive");
  await keyboard.down("w");
  await expect((picture) => cyan(120)(picture) && !cyan(360)(picture), "W does not take cyan's Paddle to the top");
  check(orange(360)(await visit.picture()), "W moves orange's Paddle");
  await keyboard.down("Space");
  await expect(turned(180, 90), "Space does not wind cyan's Paddle up");
  await keyboard.up("Space");
  await keyboard.up("w");
  await keyboard.down("ArrowDown");
  await expect((picture) => orange(600)(picture) && !orange(360)(picture), "the down arrow does not take orange's Paddle to the bottom");
  await keyboard.down("ShiftRight");
  await expect(turned(1100, 630), "Right Shift does not wind orange's Paddle up");
  await keyboard.up("ShiftRight");
  await keyboard.up("ArrowDown");
  visit.noError("mypong");
  await visit.close();
}

// Cyan's Paddle by the mouse. The key on the title is what the browser wants to see for the lock,
// which goes with Esc: then the game pauses (#283), with the pointer free, until a key plays on.
async function mypongFollowsTheMouse(site) {
  const visit = await site.play(site.build(MYPONG));
  const { page } = visit;
  const { mouse } = page;
  const cyan = (y) => (picture) => shows(picture, { at: [192, y], colour: [0x75, 0xce, 0xc8] });
  const YELLOW = [0xed, 0xf1, 0x71];
  const turned = (y) => (picture) => {
    for (let i = -20; i <= 20; i++) if (same(picture.at(180 + i, y), YELLOW)) return true;
    return false;
  };
  const expect = async (holds, what) => check(holds(await visit.until(holds)), what, visit.errors.join("\n"));
  const locks = (locked) => page.waitForFunction((it) => (document.pointerLockElement !== null) === it, locked, { timeout: WAIT })
    .then(() => true, () => false);
  await onMypongsTitle(visit, "0", "2"); // which gives player 1 the mouse
  check(await locks(true), "mypong does not lock the pointer");
  await expect(cyan(360), "cyan's Paddle does not arrive");
  await mouse.move(600, 300);
  await mouse.move(600, 600);
  await expect((picture) => cyan(600)(picture) && !cyan(360)(picture) && !turned(600)(picture), "the Paddle does not go where the hand does");
  await mouse.down();
  await sleep(100);
  await mouse.move(600, 570);
  await expect(turned(600), "a flick with the button held does not wind the Paddle up");
  await mouse.up();

  await page.evaluate(() => document.exitPointerLock()); // what Esc comes to
  check(await locks(false), "the browser keeps the pointer");
  await sleep(500);
  // The frame around the pause menu.
  const paused = (picture) => shows(picture, { at: [305, 300], colour: [0x55, 0x55, 0x5f] });
  await expect(paused, "mypong does not pause as the pointer is taken back");
  check(await locks(false), "mypong takes the pointer back by itself");
  check((await cursor(page)) !== "none", "the pointer is free and cannot be seen");
  await page.keyboard.press("Enter");
  await expect((picture) => !paused(picture) && cyan(600)(picture), "Enter does not go on with the Match");
  check(await locks(true), "the pointer is not locked again");
  await page.keyboard.press("p");
  await expect(paused, "P does not pause");
  check(await locks(false), "the pause menu keeps the pointer");
  await page.keyboard.press("Space");
  await expect((picture) => !paused(picture) && !turned(600)(picture), "Space does not go on");
  check(await locks(true), "the pointer is not locked after the pause");
  visit.noError("mypong with the mouse");
  await visit.close();
}

// What a visit left is there after a reload (#276): the Highscore, the CPU level, what Adaptive
// has learnt, who has the mouse (#281), the volumes and the sound's switch (#283).
async function mypongKeepsWhatAVisitLeft(site) {
  const folder = path.join(site.scratch, "kept");
  await cp(path.dirname(MYPONG), folder, { recursive: true });
  const entry = path.join(folder, "mypong.ludo");
  const source = await readFile(entry, "utf8");
  const [before, frame] = source.split("\nframe(");
  const lastServe = await readFile(path.join(ROOT, "tools/mypong-last-serve.ludo"), "utf8");
  await writeFile(entry, 'use "./rules/cpu_levels.ludo"\nuse "./rules/session.ludo"\n' +
    `${before}\n${lastServe}\nframe(${frame}`);
  const visit = await site.play(site.build(entry, "kept"));
  check(await visit.heard("level 1, highscore 0, skill 1.0, tries 0, mouse 0, music 10, sound true"), "mypong's first visit found something",
        [...visit.lines, ...visit.errors].join("\n"));
  // The end screen, whose frame is in the winner's colour. The browser writes a save after its turn.
  const ended = (picture) => shows(picture, { at: [640, 148], colour: [0x75, 0xce, 0xc8] });
  check(ended(await visit.until(ended)), "mypong's Match has no end screen", visit.errors.join("\n"));
  await sleep(500);
  await visit.again();
  check(await visit.heard("level 4, highscore 70, skill 1.25, tries 1, mouse 1, music 9, sound false"), "mypong forgot after a reload",
        [...visit.lines, ...visit.errors].join("\n"));
  visit.noError("mypong's second visit");
  await visit.close();
}

// The title, a whole Match, its end screen, one against the CPU, the help, the Playground, the pause
// menu and Attract mode, by the game's own scripted players.
async function mypongIsPlayedThrough(site) {
  const visit = await site.play(site.build(MYPONG_THROUGH));
  check(await visit.heard("PLAYED THROUGH", LONG_WAIT), "mypong was not played through",
        [...visit.lines, ...visit.errors].join("\n"));
  visit.noError("mypong played through");
  await visit.close();
}

// Run in the page before it loads. A pad that is not there: Chromium shows the page none, so the page
// is given one.
function aMadeUpPad() {
  const button = (pressed) => ({ pressed, touched: pressed, value: pressed ? 1 : 0 });
  window.pad = {
    id: "made up (STANDARD GAMEPAD Vendor: 045e Product: 028e)", index: 0, connected: true,
    mapping: "standard", timestamp: 1, axes: [0, 0, 0, 0],
    buttons: Array.from({ length: 17 }, () => button(false)),
  };
  let there = [];
  navigator.getGamepads = () => there;
  window.press = (down = true) => {
    window.pad.buttons[0] = button(down);
    window.pad.timestamp++;
  };
  window.steer = (y) => {
    window.pad.axes = [0, y, 0, 0];
    window.pad.timestamp++;
  };
  const tell = (what) => window.dispatchEvent(Object.assign(new Event(what), { gamepad: window.pad }));
  window.plugIn = () => {
    there = [window.pad];
    tell("gamepadconnected");
  };
  window.unplug = () => {
    there = [null];
    tell("gamepaddisconnected");
  };
}

// One gamepad beside the keyboard, which mypong makes no player's (#291): each moves its own Paddle,
// and the gamepad's stops where it is once it is unplugged.
async function mypongPlaysWithAPadAndTheKeyboard(site) {
  const visit = await site.play(site.build(MYPONG), {}, aMadeUpPad);
  const { page } = visit;
  const cyan = (y) => (picture) => shows(picture, { at: [192, y], colour: [0x75, 0xce, 0xc8] });
  const orange = (y) => (picture) => shows(picture, { at: [1088, y], colour: [0xd0, 0x78, 0x3c] });
  const expect = async (holds, what) => check(holds(await visit.until(holds)), what, visit.errors.join("\n"));
  await onMypongsTitle(visit, "2");
  await expect((picture) => cyan(360)(picture) && orange(360)(picture), "mypong's Paddles do not arrive");
  await page.evaluate(() => window.plugIn());
  await sleep(300);
  await page.evaluate(() => window.press());
  await sleep(100);
  await page.evaluate(() => { window.press(false); window.steer(1); });
  await page.keyboard.down("w");
  await expect((picture) => orange(600)(picture) && !orange(360)(picture),
               "the stick does not take orange's Paddle to the bottom");
  await expect((picture) => cyan(120)(picture) && !cyan(360)(picture), "W does not take cyan's Paddle to the top");
  await page.keyboard.up("w");
  await page.evaluate(async () => {
    window.steer(-1);
    await new Promise((done) => setTimeout(done, 250));
    window.unplug();
  });
  await sleep(1200); // enough to be at the top
  const picture = await visit.picture();
  check(!orange(640)(picture), "the stick does not take orange's Paddle up");
  check(!orange(120)(picture), "an unplugged gamepad leaves its Paddle moving");
  await page.keyboard.down("ArrowDown");
  await expect(orange(600), "orange's own keys do not have the Paddle of a gamepad that is unplugged");
  await page.keyboard.up("ArrowDown");
  visit.noError("mypong with a pad");
  await visit.close();
}

// Whether there is one, for slot 0 (ch6 6.4.6.1). A page is shown none before its first press.
async function theProgramKnowsWhenAPadIsUnplugged(site) {
  const address = site.build(await site.program("pad-present",
    "persist was: !i32 = -1\nframe(screen: !Target, scratch: !Scratch)\n  now: i32 = 0\n" +
    "  now = 1 if $.input.gamepad_present()\n" +
    "  if now != was then\n    text: ![48]u8 = { [_] = 0 }\n" +
    '    $.print(format(text!, "gamepad {}, played {}", $.input.gamepad_present(), $.input.connected()))\n' +
    "  end\n  was! = now\nend\n"));
  const visit = await site.play(address, {}, aMadeUpPad);
  const { page } = visit;
  const hears = async (line, what) => check(await visit.heard(line), what, visit.lines.join("\n"));
  await hears("gamepad false, played false", "there is a gamepad before its first press");
  await page.evaluate(() => window.plugIn());
  await hears("gamepad true, played false", "a gamepad that is plugged in is not there");
  await page.evaluate(() => window.press());
  await sleep(200);
  await page.evaluate(() => { window.press(false); window.unplug(); });
  await hears("gamepad false, played true", "an unplugged gamepad is still there, or took who played with it");
  visit.lines.length = 0;
  await page.evaluate(() => window.plugIn());
  await hears("gamepad true, played true", "a gamepad that is back is not there");
  visit.noError("an unplugged gamepad");
  await visit.close();
}

async function aPadStartsTheGame(site) {
  const visit = await site.play(site.build(INVADERS), {}, aMadeUpPad);
  await visit.until((picture) => shows(picture, TITLE));
  await visit.page.evaluate(() => window.plugIn());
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
  const visit = await site.play(site.build(INVADERS), { deviceScaleFactor: ratio });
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
    const context = canvas.getContext("webgl") ?? canvas.getContext("webgl2"); // the web runner's own
    return context.getContextAttributes().alpha === false;
  }), "the drawing surface is not opaque");
  visit.noError("a resize");
  await visit.close();
}

// In a frame of a page that is longer than the tab, where an unhandled key or wheel scrolls that page.
async function theGameDoesNotScrollThePage(site) {
  site.build(INVADERS);
  const visit = await site.visit("/embed.html");
  const { page } = visit;
  await visit.play(page.frameLocator("iframe"));
  await visit.until((picture) => same(picture.at(320, 4), SPACE));
  for (const key of ["Space", "ArrowDown", "ArrowRight", "ArrowUp", "ArrowDown"]) {
    await page.keyboard.press(key);
  }
  await sleep(300);
  const scrolled = () => page.evaluate(() => scrollY);
  await page.keyboard.press("z");
  const game = await visit.until((picture) => shows(picture, FRAMED_SHIELD));
  check(shows(game, FRAMED_SHIELD), "the click did not give the game in a frame the keyboard");
  check((await scrolled()) === 0, "a key of the game scrolled the page around it");
  await page.mouse.move(320, 180);
  await page.mouse.wheel(0, 300);
  await sleep(300);
  check((await scrolled()) === 0, "the wheel over the game scrolled the page around it");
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
  const visit = await site.play(address);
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

// What is typed (ch6 6.5.6), and what a key is called on other keyboards (6.5.2.3). Playwright's own
// keyboard is a US one, so the keys go to Chromium as another layout sends them.
async function theProgramReadsWhatIsTyped(site) {
  const named = { plus: "plus", equals: "equals", a: "a", f: "f", one: "digit_1", bracket: "right_bracket" };
  const address = site.build(await site.program("typed",
    "frame(screen: !Target, scratch: !Scratch)\n" +
    "  now := $.input.text()\n" +
    "  $.print(now) if now.len != 0\n" +
    Object.entries(named).map(([says, key]) =>
      `  $.print("${says}") if $.input.key_pressed($.input.Key.${key})\n`).join("") +
    '  $.print("plus is up") if $.input.key_released($.input.Key.plus)\n' +
    '  $.print("end") if $.input.key_pressed($.input.Key.escape)\nend\n'));
  const visit = await site.play(address);
  await visit.page.waitForFunction(() => document.querySelector("canvas").width > 300);
  await sleep(300);
  const session = await visit.context.newCDPSession(visit.page);
  const press = async (code, key, text = key) => {
    await session.send("Input.dispatchKeyEvent", { type: "keyDown", code, key, text });
    await sleep(50);
    await session.send("Input.dispatchKeyEvent", { type: "keyUp", code, key });
    await sleep(50);
  };
  // What the page printed since the last time, up to the program's own "end".
  const says = async (want, what) => {
    await press("Escape", "Escape", "");
    await visit.heard("end");
    const got = visit.lines.splice(0).filter((line) => !/ScriptProcessorNode|GL Driver Message/.test(line));
    check(got.join(" ") === `${want} end`.trim(), what, got.join(" "));
  };
  await visit.page.keyboard.press("Shift+Equal");
  await says("+ equals", "Shift and = on a US keyboard");
  await press("BracketRight", "+");
  await says("+ plus plus is up", "the + key of a German keyboard");
  await press("KeyQ", "a");
  await says("a a", "the A of a French keyboard");
  await press("KeyA", "\u0444");
  await says("\u0444 a", "a Russian letter, which is the US key's");
  await press("Digit1", "+");
  await says("+ one", "the 1 of a Czech keyboard");
  await press("KeyE", "\u00e9"); // as a dead key and then E come out
  await says("\u00e9", "a letter of two bytes");
  await press("Enter", "Enter", "\r");
  await press("Tab", "Tab", "");
  await press("Backspace", "Backspace", "");
  await says("", "Enter, Tab and Backspace are no text");
  const kept = await visit.page.evaluate(() => ["PageDown", "End"].map((code) => {
    const down = new KeyboardEvent("keydown", { code, key: code, bubbles: true, cancelable: true });
    window.dispatchEvent(down);
    return down.defaultPrevented;
  }));
  check(kept.every(Boolean), "Page Down and End scroll the page where the program reads text");
  visit.noError("typing");
  await visit.close();
}

// The mouse as Chromium has it, in a tab with bars above and below the canvas and two pixels to
// each of CSS's. The example draws its mark where it reads the pointer.
async function theMarkFollowsThePointer(site) {
  const visit = await site.play(site.build(POINTER),
    { viewport: { width: 1000, height: 1000 }, deviceScaleFactor: 2 });
  const { mouse } = visit.page;
  const marked = (x, y, colour) => (picture) => same(picture.at(x * 2, y * 2), colour);
  const expect = async (x, y, colour, what) => {
    const picture = await visit.until(marked(x, y, colour));
    check(marked(x, y, colour)(picture), what, `${picture.at(x * 2, y * 2)}, not ${colour}`);
  };
  await expect(4, 500, [24, 26, 40], "the example does not start"); // before that it has no mouse
  await mouse.move(400, 500);
  await expect(400, 500, [240, 230, 200], "there is no mark under the pointer");
  await mouse.move(700, 300);
  await expect(700, 300, [240, 230, 200], "the mark did not follow the pointer");
  await expect(400, 500, [24, 26, 40], "the mark is still where the pointer was");
  for (const [button, colour] of [["left", [230, 80, 70]], ["middle", [90, 200, 110]], ["right", [80, 140, 240]]]) {
    await mouse.down({ button });
    await expect(700, 300, colour, `the ${button} button does not change the mark`);
    await mouse.up({ button });
    await expect(700, 300, [240, 230, 200], `the ${button} button did not come up`);
  }
  await expect(740, 300, [24, 26, 40], "the mark is larger than it should be");
  await mouse.wheel(0, -2000); // ten notches: made up at two pixels to one, a wheel is halved
  await expect(740, 300, [240, 230, 200], "the wheel does not change the mark");
  visit.noError("the pointer");
  await visit.close();
}

// The numbers a program reads: canvas points, two to a pixel here, and not clamped in the bars, which
// are 20 pixels high.
async function theProgramReadsThePointer(site) {
  const address = site.build(await site.program("pointer-read",
    "persist was: !$.vec2 = $.vec2(0.0, 0.0)\n" +
    "frame(screen: !Target, scratch: !Scratch)\n" +
    "  text: ![96]u8 = { [_] = 0 }\n  at := $.input.pointer_position()\n" +
    "  if at.x != was.x or at.y != was.y then\n" +
    '    $.print(format(text!, "{} {} {}", at.x as i32, at.y as i32, $.input.pointer_over()))\n' +
    "  end\n  was! = at\n" +
    '  $.print("pressed") if $.input.pointer_pressed($.input.PointerButton.right)\n' +
    '  $.print("released") if $.input.pointer_released($.input.PointerButton.right)\n' +
    '  $.print(format(text!, "down {}", $.input.scroll().y)) if $.input.scroll().y != 0.0\n  $.print(format(text!, "across {}", $.input.scroll().x)) if $.input.scroll().x != 0.0\n' +
    '  $.print("keyboard") if $.input.last_source() == $.input.Source.keyboard\n' +
    '  $.print("mouse") if $.input.last_source() == $.input.Source.mouse\nend\n'));
  const visit = await site.play(address, { viewport: { width: 640, height: 400 } }, () => {
    window.menus = [];
    window.addEventListener("contextmenu", (event) => window.menus.push(event.defaultPrevented));
  });
  const { mouse, keyboard } = visit.page;
  const hears = async (line, what) => check(await visit.heard(line), what, visit.lines.slice(-20).join("\n"));
  await hears("0 -40 false", "the program does not start"); // before that it has no mouse
  await mouse.move(160, 200);
  await hears("320 360 true", "the position is not in canvas points");
  await mouse.move(160, 5);
  await hears("320 -30 false", "the position is clamped in a bar");
  await hears("mouse", "the mouse is not what was used last");
  await mouse.move(320, 200);
  await hears("640 360 true", "the position is not in canvas points");
  await mouse.click(320, 200, { button: "right" });
  await hears("pressed", "the press of a click was lost");
  await hears("released", "the release of a click was lost");
  check(await visit.page.evaluate(() => window.menus.length === 1 && window.menus[0]),
        "the browser opens its menu over the game");
  await mouse.wheel(0, 100);
  await hears("down 1.0", "the wheel was lost");
  await mouse.wheel(100, 0);
  await hears("across 1.0", "the wheel's sideways roll was lost");
  visit.lines.length = 0;
  await keyboard.press("z");
  await hears("keyboard", "the keyboard is not what was used last");
  visit.noError("reading the pointer");
  await visit.close();
}

// A program that asks for the lock at a click, or at key z, and says what is so. r lets go of it, s
// stops the program in the frame that asks. The motion is summed from when the lock began.
const LOCK = "persist was: !bool = false\npersist sum: !$.vec2 = $.vec2(0.0, 0.0)\n" +
  "persist begun: !bool = false\n" +
  "frame(screen: !Target, scratch: !Scratch)\n" +
  '  $.print("begun") if not begun\n  begun! = true\n' +
  "  text: ![96]u8 = { [_] = 0 }\n  now := $.input.pointer_locked()\n" +
  "  far := $.input.pointer_motion()\n" +
  "  if now != was then\n" +
  '    $.print("locked") if now\n    $.print("free") if not now\n' +
  "    sum! = $.vec2(0.0, 0.0)\n  end\n  was! = now\n" +
  "  if far.x != 0.0 or far.y != 0.0 then\n    sum! += far\n" +
  "    at := $.input.pointer_position()\n" +
  '    $.print(format(text!, "{} {} at {} {}", sum.x as i32, sum.y as i32, at.x as i32, at.y as i32))\n  end\n' +
  "  $.input.set_cursor_visible(not $.input.key_down($.input.Key.h))\n" +
  '  $.print("hidden") if not $.input.cursor_visible()\n' +
  "  asks := $.input.pointer_pressed($.input.PointerButton.left) or $.input.key_pressed($.input.Key.z)\n" +
  "  stops := $.input.key_pressed($.input.Key.s)\n" +
  '  $.print("asked") if asks\n' +
  "  $.input.request_pointer_lock() if asks or stops\n" +
  "  $.input.release_pointer_lock() if $.input.key_pressed($.input.Key.r)\n" +
  '  $.panic("enough") if stops\nend\n';

const isLocked = (page) => page.evaluate(() => document.pointerLockElement === document.querySelector("canvas"));
const cursor = (page) => page.evaluate(() => getComputedStyle(document.querySelector("canvas")).cursor);

// The lock as Chromium has it (ch6 6.4.11), two canvas points to a pixel.
async function aClickLocksThePointer(site) {
  const visit = await site.play(site.build(await site.program("lock", LOCK)), { viewport: { width: 640, height: 360 } });
  const { page } = visit;
  const { mouse, keyboard } = page;
  const hears = async (line, what) => check(await visit.heard(line), what, visit.lines.slice(-20).join("\n"));
  await hears("begun", "the program does not start");
  await mouse.move(300, 100);
  await mouse.move(320, 180); // the first place it is seen at is no motion
  await mouse.click(320, 180);
  await hears("locked", "a click did not get the lock");
  check(await isLocked(page), "the program says that it is locked, and the browser does not");
  await mouse.move(330, 175);
  await hears("20 -10 at 640 360", "the motion under the lock is not what the hand did");
  await mouse.move(600, 175);
  await hears("560 -10 at 640 360", "the motion ends where the window does");

  // What Esc comes to: the browser takes the lock back, and tells the page. The hand moves on.
  visit.lines.length = 0;
  await page.evaluate(() => document.exitPointerLock());
  await hears("free", "the program was not told that the lock is gone");
  await mouse.move(100, 100);
  await mouse.move(110, 100);
  await hears("20 0 at 220 200", "the way back from the lock is told as motion");
  visit.lines.length = 0;
  await mouse.down({ button: "right" }); // which asks for nothing
  await mouse.up({ button: "right" });
  await sleep(300);
  check(!(await isLocked(page)), "a click took the lock again, and the program did not ask");
  await mouse.click(110, 100);
  await hears("locked", "the lock cannot be had again");
  await keyboard.press("r");
  await hears("free", "the program cannot let go of the lock");
  check(!(await isLocked(page)), "the browser still has the lock");

  check((await cursor(page)) !== "none", "the cursor is hidden, and nobody asked");
  await keyboard.down("h");
  await hears("hidden", "the program does not see that the cursor is hidden");
  check((await cursor(page)) === "none", "the cursor is not hidden");
  await keyboard.up("h");
  await page.waitForFunction(() => getComputedStyle(document.querySelector("canvas")).cursor !== "none", null, { timeout: WAIT })
    .catch(() => check(false, "the cursor does not come back"));
  visit.noError("the lock");

  await mouse.click(110, 100);
  await page.waitForFunction(() => document.pointerLockElement !== null, null, { timeout: WAIT }).catch(() => {});
  await keyboard.down("h"); // and it stops with the lock and without a cursor
  await sleep(100);
  await keyboard.press("s");
  check((await visit.stopped()).includes("enough"), "there was no fault");
  await sleep(300);
  check(!(await isLocked(page)), "a stopped game keeps the pointer");
  check((await cursor(page)) !== "none", "a stopped game keeps the cursor hidden");
  await visit.close();
}

// The page around a game takes the keyboard, as claude.ai can: the player still has the lock, and a
// click brings the keyboard back.
async function thePageAroundLeavesTheLock(site) {
  site.build(await site.program("lock", LOCK));
  const visit = await site.visit("/embed.html?game=lock");
  const { page } = visit;
  const frame = page.frames()[1];
  const hears = async (line, what) => check(await visit.heard(line), what, visit.lines.slice(-20).join("\n"));
  await visit.play(frame);
  await hears("begun", "the program does not start in a frame");
  await page.mouse.move(320, 180);
  await page.mouse.click(320, 180);
  await hears("locked", "a click did not get the lock in a frame");
  await page.locator("input").focus();
  check(!(await frame.evaluate(() => document.hasFocus())), "the frame kept the keyboard, so this shows nothing");
  await sleep(300);
  check(!visit.lines.includes("free") && await isLocked(frame), "the page around the game ends the lock");
  await page.mouse.click(320, 180);
  await page.keyboard.press("r");
  await hears("free", "a click does not bring the keyboard back");
  visit.noError("the lock in a frame");
  await visit.close();
}

// A program that asks in every frame is heard once until the browser has answered, and then again.
// This browser takes its time, and grants nothing at first.
async function theLockIsAskedForOneAtATime(site) {
  const visit = await site.visit(site.build(await site.program("asks", "frame(screen: !Target, scratch: !Scratch)\n" +
    '  $.input.request_pointer_lock()\n  $.print("locked") if $.input.pointer_locked()\nend\n')));
  const { page } = visit;
  await page.evaluate(() => {
    const ask = HTMLCanvasElement.prototype.requestPointerLock;
    window.asked = window.waiting = window.most = 0;
    HTMLCanvasElement.prototype.requestPointerLock = async function () {
      window.most = Math.max(window.most, ++window.waiting);
      await new Promise((answer) => setTimeout(answer, 200));
      window.waiting--;
      if (++window.asked < 3) throw new Error("made up: not yet");
      return ask.call(this);
    };
  });
  await visit.play();
  check(await visit.heard("locked"), "a program that asks in every frame does not get the lock");
  const most = await page.evaluate(() => window.most);
  check(most === 1, "the browser is asked again before it has answered", `${most} at once`);
  visit.noError("asking in every frame");
  await visit.close();
}

// The page clicks its own button and presses the game's key, which is no hand of a player's, so
// Chromium refuses. (Playwright's evaluate would count as one.) Then someone does click. The second
// visit is refused by a browser of the older kind, which throws.
async function aRefusedLockDoesNoHarm(site) {
  const address = site.build(await site.program("lock", LOCK));
  const alone = () => {
    const press = () => {
      for (const type of ["keydown", "keyup"]) {
        window.dispatchEvent(new KeyboardEvent(type, { code: "KeyZ", key: "z", bubbles: true, cancelable: true }));
      }
    };
    const start = () => {
      const button = document.querySelector("#play:enabled");
      if (button === null) return setTimeout(start, 20);
      button.click();
      setTimeout(press, 500);
    };
    start();
  };
  const throws = () => {
    HTMLCanvasElement.prototype.requestPointerLock = () => { throw new Error("made up: no lock"); };
  };
  for (const older of [false, true]) {
    const visit = await site.visit(address, {}, alone);
    const { page } = visit;
    if (older) await page.evaluate(throws);
    check(await visit.heard("asked"), "the program did not ask");
    await sleep(500);
    check(!visit.lines.includes("locked"), "the lock was not refused, so this shows nothing");
    await page.mouse.move(100, 100);
    await page.mouse.move(110, 100);
    const moved = () => visit.lines.some((line) => line.endsWith(" at 110 100"));
    for (const end = Date.now() + WAIT; !moved() && Date.now() < end;) await sleep(20);
    check(moved(), "the game does not go on after a refusal", visit.lines.join("\n"));
    visit.noError("a refused lock");
    if (!older) {
      await page.mouse.click(110, 100);
      check(await visit.heard("locked"), "a click after the refusal did not get the lock");
    }
    await visit.close();
  }
}

async function printingReachesTheConsole(site) {
  const address = site.build(await site.program("hello", '$.print("hello, tab")\n'));
  const visit = await site.play(address);
  check(await visit.heard("hello, tab"), "$.print is not in the console",
        [...visit.lines, ...visit.errors].join("\n"));
  visit.noError("$.print");
  await visit.close();
}

// The é is two bytes, and a place is in characters. The mark-up is the program's own text.
async function aFaultIsShownOverTheGame(site) {
  const address = site.build(await site.program("fault",
    "-- é\npersist turns: !u32 = 0\nframe(screen: !Target, scratch: !Scratch)\n" +
    "  turns! += 1\n" + '  $.print("turn")\n' +
    "  screen!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.vec2(1280.0, 720.0), paint = $.rgb8(0, 90, 160) })\n" +
    "  if turns == 30 then\n" + '    $.panic("no <b>rock</b>, é")\n' + "  end\nend\n"));
  const visit = await site.play(address);
  const shown = await visit.stopped();
  check(shown.includes("panic: no <b>rock</b>, é"), "the fault's message is not on the page", shown);
  check(shown.includes("fault.ludo:8:5"), "the fault's place is not on the page", shown);
  check(same((await visit.picture()).at(4, 4), [0, 90, 160]), "the message is not over the last picture");
  const reports = visit.errors.filter((line) => line.includes('"producer":"fault"'));
  check(reports.length === 1, "the console does not have the fault's message once", visit.errors.join("\n"));
  check(visit.exceptions.length === 1 && visit.exceptions[0].includes("fault.ludo:8:5"),
        "the fault is not an exception that names its place", visit.exceptions.join("\n"));
  await sleep(500);
  const turns = visit.lines.filter((line) => line === "turn").length;
  check(turns === 30, `${turns} turns began, and the thirtieth faulted`);
  await visit.close();
}

// Longer than a message's room in the report, so the page shows the text that is whole.
async function aBuiltMessageIsShownWhole(site) {
  const address = site.build(await site.program("built",
    "fn check(n: i32)\n  room: ![400]u8 = { [_] = 0 }\n" +
    `  $.assert(n > 9, format(room!, "expected {}, got {}, ${"m".repeat(300)}", 9 as i32, n))\nend\n` +
    "frame(screen: !Target, scratch: !Scratch)\n  check(7)\nend\n"));
  const visit = await site.play(address);
  const shown = await visit.stopped();
  check(shown.includes(`built.ludo:3:12: assert failed: expected 9, got 7, ${"m".repeat(300)}`),
        "the built message is not whole on the page", shown);
  await visit.close();
}

// The browser's own stack is small, and is what must not run out first (#259).
async function callsWithoutAnEndAreAFault(site) {
  const address = site.build(await site.program("recurses",
    "fn again(of: fn(i32) -> i32, n: i32) -> i32\n  if n > 0 then\n    return of(n)\n  end\n  0\nend\n" +
    "fn on(n: i32) -> i32\n  again(on, n) + 1\nend\n" +
    "frame(screen: !Target, scratch: !Scratch)\n  _ = on(1)\nend\n"));
  const visit = await site.play(address);
  const shown = await visit.stopped();
  check(shown.includes("no memory is left to call "), "calls without an end are no fault", shown);
  await visit.close();
}

async function whatCannotStartSaysWhy(site) {
  const frame = "frame(screen: !Target, scratch: !Scratch)\n";
  const cases = [
    // The style is one the host does not draw yet, and the program checks.
    ["smooth", "$.graphics.set_canvas($.graphics.Style.smooth)\n" + frame + "end\n", "smooth.ludo:2:1: "],
    // What packaging lets through (#228): a function nobody knows is called, and an image
    // that is there and is not one.
    ["unchecked", "fn sized()\n  size: $.vec2 = { 1.0, 2.0 }\nend\n" + frame + "  sized()\nend\n",
     "cannot run all of the program"],
    ["asset", 'extern image rock = "rock.png"\n' + frame + "end\n", "asset.ludo:1:1: cannot load"],
    ["top", '$.panic("at once")\n' + frame + "end\n", "top.ludo:1:1: panic: at once"],
  ];
  for (const [name, source, reason] of cases) {
    const entry = await site.program(name, source);
    await writeFile(path.join(path.dirname(entry), "rock.png"), "not a picture");
    const visit = await site.play(site.build(entry));
    const shown = await visit.stopped();
    check(shown.includes(reason), `${name} does not say why it cannot start`, shown);
    await visit.close();
  }
  const visit = await site.play(site.build(INVADERS), {}, () => {
    HTMLCanvasElement.prototype.getContext = () => null; // a browser without WebGL
  });
  const shown = await visit.stopped();
  check(shown.includes("cannot open the window"), "without WebGL there is no reason", shown);
  await visit.close();
}

async function aMissingFileSaysSo(site) {
  // A run that was stopped in here leaves a folder without game.json, which is not built over.
  await rm(path.join(site.web, "missing"), { recursive: true, force: true });
  const address = site.build(await site.program("missing", '$.print("ran")\n'));
  for (const file of ["ludo.js", "ludo.wasm", "game.json", "game/missing.ludo"]) {
    const there = path.join(site.web, "missing", file);
    await rename(there, `${there}.away`);
    const visit = await site.visit(address);
    const shown = await visit.stopped();
    check(shown.includes("did not load"), `without ${file} the page does not say so`, shown);
    check(await visit.page.getByRole("button").count() === 0, `without ${file} there is still a button`);
    await visit.close();
    await rename(`${there}.away`, there);
  }
}

// Run in the page: keeps what goes to the speakers, a chunk of 1024 frames at a time.
function listen() {
  const connect = AudioNode.prototype.connect;
  window.chunks = []; // each the number of its frames that are not silence
  window.peaks = []; // and how loud it gets
  AudioNode.prototype.connect = function (to, ...rest) {
    if (to instanceof AudioDestinationNode) {
      const ear = this.context.createScriptProcessor(1024, 2, 1);
      ear.onaudioprocess = ({ inputBuffer }) => {
        const [left, right] = [inputBuffer.getChannelData(0), inputBuffer.getChannelData(1)];
        window.rate = inputBuffer.sampleRate;
        window.chunks.push(left.filter((value, i) => value !== 0 || right[i] !== 0).length);
        window.peaks.push(left.reduce((most, value) => Math.max(most, Math.abs(value)), 0));
      };
      connect.call(this, ear);
      connect.call(ear, to);
    }
    return connect.call(this, to, ...rest);
  };
}

const TONE = '$.audio.play({ waveform = $.audio.Waveform.square, frequency = 400.0, amplitude = 0.1, pan = 0.0';

// The browser says which refresh of the screen each call is for, and the call comes later than that
// by whatever else the page did.
async function aTurnIsTakenByTheScreensTime(site) {
  const visit = await site.visit(site.build(await site.program("paced", "persist n: !i32 = 0\n" +
    "frame(screen: !Target, scratch: !Scratch)\n  n! += 1\n  text: ![32]u8 = { [_] = 0 }\n" +
    '  $.print(format(text!, "turn {}", n))\nend\n')));
  // Two calls one after the other, which say that they are for refreshes 1/60 s apart.
  await visit.page.evaluate(() => {
    const ask = window.requestAnimationFrame.bind(window);
    let waiting = [], time = 1000;
    window.calls = 0;
    Object.defineProperty(document.timeline, "currentTime", { get: () => time });
    const call = () => {
      time += 1000 / 60;
      const now = waiting;
      waiting = [];
      window.calls += now.length;
      for (const each of now) each(time);
    };
    window.requestAnimationFrame = (each) => {
      if (waiting.push(each) === 1 && !window.inside) {
        ask(() => {
          window.inside = true;
          call();
          call();
          window.inside = false;
          if (waiting.length !== 0) window.requestAnimationFrame(waiting.pop());
        });
      }
      return 1;
    };
  });
  await visit.play();
  check(await visit.heard("turn 60"), "the program does not run");
  const calls = await visit.page.evaluate(() => window.calls);
  const turns = visit.lines.filter((line) => line.startsWith("turn ")).length;
  check(Math.abs(turns - calls) <= 4, "a turn is taken by when the call came and not by what it is for", `${turns} turns in ${calls} calls`);
  visit.noError("the screen's time");
  await visit.close();
}

// A quarter of a second of sound, from the first frame. All of it is heard only if the
// browser plays sound by then.
async function theFirstFrameIsHeard(site) {
  const address = site.build(await site.program("first",
    "persist turns: !u32 = 0\nframe(screen: !Target, scratch: !Scratch)\n  if turns == 0 then\n" +
    `    _ = ${TONE}, decay = 0.25, sustain = 0.0 })\n  end\n  turns! += 1\nend\n`));
  const visit = await site.play(address, {}, listen);
  await sleep(1500);
  const heard = await visit.page.evaluate(() => window.chunks.reduce((a, b) => a + b, 0) / window.rate);
  // The ear runs on the page's thread, and misses 128 frames (3 ms) each time that is busy as
  // they pass. Sound that starts late loses more: SDL takes 2048 frames (46 ms) at once.
  check(heard > 0.22 && heard < 0.255, `${heard} s of sound were heard of the first frame's 0.25`);
  visit.noError("the first sound");
  await visit.close();
}

const HUM = "persist turns: !u32 = 0\n" +
  `_ = ${TONE}, decay = 0.0, sustain = 1.0 })\n` +
  "frame(screen: !Target, scratch: !Scratch)\n  turns! += 1\n" +
  '  text: ![16]u8 = { [_] = 0 }\n  $.print(format(text!, "turn {}", turns))\n';

const silent = (chunks) => chunks.every((frames) => frames === 0);
const humming = (visit) => visit.page
  .waitForFunction(() => window.chunks.slice(-3).filter((frames) => frames > 0).length === 3, null, { timeout: WAIT })
  .then(() => true, () => false);
const chunksOf = (visit, from = 0) => visit.page.evaluate((from) => window.chunks.slice(from), from);

// Playwright cannot hide a tab. What a browser does to a hidden one is to draw no frame of
// it, so that is what is done here.
async function aHiddenTabStopsTheGame(site) {
  const address = site.build(await site.program("hum", `${HUM}end\n`));
  const visit = await site.play(address, {}, `(${listen})(); (${() => {
    const draw = window.requestAnimationFrame.bind(window);
    let held = null;
    window.requestAnimationFrame = (call) => (held !== null ? held.push(call) : draw(call));
    window.hide = () => { held = []; };
    window.show = () => {
      held.forEach((call) => draw(call));
      held = null;
    };
  }})()`);
  check(await humming(visit), "there is no sound to fall silent");
  await visit.page.evaluate(() => window.hide());
  await sleep(500); // far more than is ever queued
  const turns = visit.lines.length;
  const from = (await chunksOf(visit)).length;
  await sleep(1000);
  const heard = await chunksOf(visit, from);
  check(heard.length > 10 && silent(heard), "a hidden tab is not silent", heard.join(" "));
  check(visit.lines.length === turns, "the game went on in a hidden tab");
  await visit.page.evaluate(() => window.show());
  await sleep(500);
  const after = visit.lines.filter((line) => line.startsWith("turn "));
  check(after.every((line, i) => line === `turn ${i + 1}`), "the game did not go on from where it was");
  // Of the 90 turns that were lost none is made up: 30 are due, and a shared machine is slow.
  const more = visit.lines.length - turns;
  check(more > 0 && more < 60, `${more} turns in the half second after a hidden tab`);
  check(await humming(visit), "the sound did not come back");
  visit.noError("a hidden tab");
  await visit.close();
}

async function aFaultIsSilentOnceTheQueueIsOut(site) {
  const address = site.build(await site.program("humfault",
    `${HUM}  $.panic("enough") if turns == 60\nend\n`));
  const visit = await site.play(address, {}, listen);
  check((await visit.stopped()).includes("enough"), "there was no fault");
  await sleep(500);
  const all = await chunksOf(visit);
  await sleep(1000);
  const heard = await chunksOf(visit, all.length);
  check(!silent(all), "there was no sound before the fault");
  // Chunks that still come are what says the sound was not cut off with the device.
  check(heard.length > 10 && silent(heard), "it is not silent after a fault", heard.join(" "));
  await visit.close();
}

// The square alone is 0.07 at the left. A lowpass two octaves under it leaves a tenth of that, and
// `stop_all` ends it in the release that `stop` began, which would last a minute.
async function aFilterIsHeardAndStopAllCutsARelease(site) {
  const address = site.build(await site.program("filtered",
    "persist turns: !u32 = 0\n" +
    `voice := ${TONE}, release = 60.0, filter = $.audio.FilterType.lowpass, cutoff = 100.0 })\n` +
    "frame(screen: !Target, scratch: !Scratch)\n  turns! += 1\n" +
    "  $.audio.stop(voice) if turns == 60\n" +
    '  $.audio.stop_all() if $.input.key_pressed($.input.Key.space)\nend\n'));
  const visit = await site.play(address, {}, listen);
  await sleep(1500); // it is in its release by now
  check(await humming(visit), "a filtered voice in its release is not heard");
  const peak = await visit.page.evaluate(() => Math.max(...window.peaks));
  check(peak > 0.002 && peak < 0.02, `a filtered square gets as loud as ${peak}`);
  await visit.page.keyboard.press(" ");
  await sleep(500);
  const from = (await chunksOf(visit)).length;
  await sleep(500);
  const heard = await chunksOf(visit, from);
  check(heard.length > 5 && silent(heard), "it is not silent after stop_all", heard.join(" "));
  visit.noError("a filter");
  await visit.close();
}

// Libraries, a second module, an image, text, sound and a save: every facade.
async function theReferenceProgramPlays(site) {
  const visit = await site.play(site.build(REFERENCE));
  check(await visit.heard("elapsed: 1.0 (7 chars, 0 live)"), "the reference program does not play",
        [...visit.lines, ...visit.errors].join("\n"));
  const seen = await visit.picture();
  const later = await visit.until((picture) => !picture.bytes.equals(seen.bytes));
  check(!later.bytes.equals(seen.bytes), "the reference program's picture does not change");
  visit.noError("the reference program");
  await visit.close();
}

// Two games called main.ludo, each in its own folder. The first is in a folder no URL can
// spell as it is, and finds a module and an image outside that folder.
async function aGameMayBeInAnyFolder(site) {
  const at = (name) => path.join(site.scratch, name);
  for (const folder of ["l'été #1", "partagé/Rök %41?", "autre"]) {
    await mkdir(at(folder), { recursive: true });
  }
  const paint = (r, g, b) => "  screen!.fill_rect({ position = $.vec2(0.0, 0.0), " +
    `size = $.vec2(1280.0, 720.0), paint = $.rgb8(${r}, ${g}, ${b}) })\n`;
  const frame = (...rgb) => `frame(screen: !Target, scratch: !Scratch)\n${paint(...rgb)}end\n`;
  await copyFile(ROCK, at("partagé/Rök %41?/roc.png"));
  await writeFile(at("partagé/words.ludo"),
    'extern image rock = "Rök %41?/roc.png"\npub fn greet()\n  $.print("bonjour, été")\nend\n');
  await writeFile(at("l'été #1/main.ludo"),
    `use "../partagé/words.ludo"\nwords.greet()\n${frame(200, 40, 60)}`);
  await writeFile(at("autre/main.ludo"), frame(30, 90, 210));
  const first = site.build(at("l'été #1/main.ludo"), "l'été #1");
  const second = site.build(at("autre/main.ludo"), "autre");

  const visit = await site.play(first);
  check(await visit.heard("bonjour, été"), "a game in a folder with a French name does not play",
        [...visit.lines, ...visit.errors].join("\n"));
  const red = (picture) => same(picture.at(640, 360), [200, 40, 60]);
  check(red(await visit.until(red)), "its picture is not there");
  visit.noError("a folder with a French name");
  await visit.close();

  const other = await site.play(second);
  const blue = (picture) => same(picture.at(640, 360), [30, 90, 210]);
  check(blue(await other.until(blue)), "the second main.ludo is not in its own folder");
  await other.close();
}

// colourAt gives three numbers, or four with an alpha.
function png(width, height, colourAt) {
  const chunk = (name, data) => {
    const body = Buffer.concat([Buffer.from(name), data]);
    const [length, sum] = [Buffer.alloc(4), Buffer.alloc(4)];
    length.writeUInt32BE(data.length);
    sum.writeUInt32BE(crc32(body));
    return Buffer.concat([length, body, sum]);
  };
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0);
  header.writeUInt32BE(height, 4);
  header.set([8, colourAt(0, 0).length === 4 ? 6 : 2], 8); // 8 bits of each of r, g, b and maybe a
  const rows = [];
  for (let y = 0; y < height; y++) {
    rows.push(0); // no filter
    for (let x = 0; x < width; x++) rows.push(...colourAt(x, y));
  }
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk("IHDR", header),
                        chunk("IDAT", deflateSync(Buffer.from(rows))), chunk("IEND", Buffer.alloc(0))]);
}

// A tile that has white all round it in its sheet (ch6 4.9.8.2): laid side by side at 8/3 of its
// size, there is no line between two. Turned and flipped, with pixel centres on its edges, no
// white shows either.
async function aSliceShowsNothingOfItsNeighbours(site) {
  const [red, white] = [[230, 40, 60], [255, 255, 255]];
  const entry = await site.program("slices",
    'extern image sheet = "sheet.png"\n' +
    "tile := sheet.slice_image({ position = $.vec2(16.0, 16.0), size = $.vec2(16.0, 16.0) })\n" +
    "frame(screen: !Target, scratch: !Scratch)\n" +
    "  side: f32 = 16.0 * 8.0 / 3.0\n  turn: f32 = 0.7853982\n" +
    "  for y in 0 as i32..<6 do\n    for x in 0 as i32..<30 do\n" +
    "      screen!.fill_sprite({ image = tile, anchor = $.vec2(0.0, 0.0), size = $.vec2(side, side),\n" +
    "        position = $.vec2((x as f32) * side, (y as f32) * side) })\n" +
    "      screen!.fill_sprite({ image = tile, size = $.vec2(9.0 + (x as f32), 32.0),\n" +
    "        position = $.vec2(20.5 + 41.0 * (x as f32), 300.5 + 60.0 * (y as f32)),\n" +
    "        angle = (turn * (y as f32)) as $.Radians, flip_horizontal = x % 2 == 1,\n" +
    "        flip_vertical = x % 3 == 1 })\n" +
    "    end\n  end\nend\n");
  await writeFile(path.join(path.dirname(entry), "sheet.png"),
    png(48, 48, (x, y) => (x >= 16 && x < 32 && y >= 16 && y < 32 ? red : white)));
  const visit = await site.play(site.build(entry));
  const seen = await visit.until((picture) => same(picture.at(640, 128), red));
  const wrong = [];
  let [turned, drawn] = [0, 0];
  for (let y = 0; y < 720; y++) {
    for (let x = 0; x < 1280; x++) {
      const colour = seen.at(x, y);
      const inTiles = y < 256;
      if (!same(colour, red) && (inTiles || !same(colour, BLACK))) wrong.push([x, y, colour]);
      if (!inTiles && same(colour, red)) turned++;
      drawn++;
    }
  }
  check(wrong.length === 0, "a slice shows what is beside it",
        `${wrong.length} of ${drawn} pixels: ${JSON.stringify(wrong.slice(0, 5))}`);
  check(turned > 100_000, "the turned slices are not there", String(turned));
  visit.noError("slices");
  await visit.close();
}

// ch6 4.9.13: the pixels as the file has them, at top level and in a frame, and those of a slice. What
// is wholly see-through has kept its colour.
async function aProgramReadsThePixelsOfAnImage(site) {
  const entry = await site.program("pixels",
    'extern image sheet = "sheet.png"\n' +
    "fn count(image: $.graphics.Image, colour: u32) -> u64\n  found: !u64 = 0\n" +
    "  for p in image.read_pixels() do\n    found! += 1 if p == colour\n  end\n  found\nend\n" +
    "at_first := count(sheet, 0x00102030)\npersist told: !bool = false\n" +
    "frame(screen: !Target, scratch: !Scratch)\n  return if told\n  told! = true\n" +
    "  part := sheet.slice_image({ position = $.vec2(2.0, 1.0), size = $.vec2(2.0, 3.0) })\n" +
    "  text: ![64]u8 = { [_] = 0 }\n" +
    '  $.print(format(text!, "{} {} {}, {}", at_first, count(sheet, 0x80e6283c),\n' +
    "    count(part, 0x80e6283c), sheet.image_version()))\nend\n");
  await writeFile(path.join(path.dirname(entry), "sheet.png"),
    png(5, 4, (x) => (x < 3 ? [16, 32, 48, 0] : [230, 40, 60, 128])));
  const visit = await site.play(site.build(entry));
  check(await visit.heard("12 8 3, 1"), "the pixels of an image", visit.lines.join("\n"));
  visit.noError("pixels");
  await visit.close();
}

// ch6 4.9.3, 4.9.15: a picture that the program works out, turned by a quarter, tinted, outlined and cut.
// It changes while it runs, and then has another size.
async function aProgramDrawsPixelsOfItsOwn(site) {
  const [red, green, grey, black] = [[230, 40, 60], [10, 250, 20], [90, 90, 90], [0, 0, 0]];
  const visit = await site.play(site.build(await site.program("own",
    "persist own: !$.graphics.Image = $.graphics.create_pixel_image($.vec2(2.0, 2.0))\n" +
    "persist left: !$.graphics.Image = own.slice_image({ position = $.vec2(0.0, 0.0), size = $.vec2(1.0, 2.0) })\n" +
    "persist turn: !i32 = 0\n" +
    "fn paint(image: !$.graphics.Image, colour: u32)\n  pixels: ![]u32 = image!.get_pixels()\n" +
    "  pixels![0] = colour\nend\n" +
    "frame(screen: !Target, scratch: !Scratch)\n  turn! += 1\n" +
    "  paint(own!, 0xffe6283c) if turn == 1\n  paint(own!, 0xff0afa14) if turn == 90\n" +
    "  if turn == 180 then\n    own!.resize_image($.vec2(1.0, 1.0))\n    paint(own!, 0xff0afa14)\n  end\n" +
    "  screen!.fill_sprite({ image = own, position = $.vec2(200.0, 200.0), size = $.vec2(200.0, 200.0) })\n" +
    "  screen!.fill_sprite({ image = own, position = $.vec2(500.0, 200.0), size = $.vec2(200.0, 200.0),\n" +
    "    angle = 1.5707964 as $.Radians })\n" +
    "  screen!.fill_sprite({ image = own, position = $.vec2(800.0, 200.0), size = $.vec2(200.0, 200.0),\n" +
    "    paint = $.rgb8(90, 90, 90) })\n" +
    "  screen!.stroke_sprite({ image = own, position = $.vec2(200.0, 500.0), size = $.vec2(200.0, 200.0),\n" +
    "    thickness = 10.0, paint = $.rgb8(90, 90, 90) })\n" +
    "  screen!.fill_sprite({ image = left, position = $.vec2(500.0, 500.0), size = $.vec2(200.0, 200.0) })\nend\n")));
  const wrong = (seen, places) => {
    for (const [x, y, colour, what] of places) {
      check(same(seen.at(x, y), colour), `a pixel image: ${what}`, `${seen.at(x, y)}, not ${colour}`);
    }
  };
  wrong(await visit.until((picture) => same(picture.at(150, 150), red)), [
    [150, 150, red, "its pixel"], [250, 150, black, "beside it, which is see-through"], [150, 250, black, "below it"],
    [550, 150, red, "turned"], [450, 150, black, "where it was before the turn"],
    [750, 150, grey, "tinted"], [850, 250, black, "tinted, where it is see-through"],
    [150, 401, grey, "its outline"], [150, 450, black, "inside its outline"], [200, 450, grey, "the outline's right side"],
    [450, 450, red, "a slice"], [500, 550, black, "a slice, where it is see-through"]]);
  wrong(await visit.until((picture) => same(picture.at(150, 150), green)), [
    [150, 150, green, "another colour"], [550, 150, green, "another colour, turned"], [580, 450, green, "another in a slice"]]);
  wrong(await visit.until((picture) => same(picture.at(250, 250), green)), [
    [250, 250, green, "one pixel over the whole"], [850, 250, grey, "that, tinted"],
    [580, 450, black, "a slice that no longer fits"], [200, 598, grey, "the outline of one pixel"]]);
  visit.noError("a pixel image");
  await visit.close();
}

// ch6 4.9.16: two PNGs from their bytes into one image, each drawn over the left half beside the same file,
// declared. In between comes one that is damaged, which changes nothing.
async function aProgramDecodesPictures(site) {
  const [red, green, black] = [[230, 40, 60], [10, 250, 20], [0, 0, 0]];
  const first = png(2, 2, (x, y) => (x === y ? [...red, 255] : [16, 32, 48, 0]));
  const second = png(3, 1, (x) => (x === 1 ? green : red));
  const damaged = Buffer.from(second);
  damaged[damaged.length - 20] ^= 1;
  const constant = (name, data) => `const ${name}: [${data.length}]u8 = { ${[...data].join(", ")} }\n`;
  const entry = await site.program("decoded",
    'extern image first = "first.png"\nextern image second = "second.png"\n' +
    constant("FIRST", first) + constant("SECOND", second) + constant("DAMAGED", damaged) +
    "persist own: !$.graphics.Image = $.graphics.create_pixel_image($.vec2(1.0, 1.0))\npersist turn: !i32 = 0\n" +
    "fn damage(image: !$.graphics.Image)\n  image!.decode_image(DAMAGED) rescue err then\n" +
    '    $.print("malformed") if err == $.graphics.DecodeError.malformed\n    return\n  end\nend\n' +
    "frame(screen: !Target, scratch: !Scratch)\n  turn! += 1\n  declared: !$.graphics.Image = first\n" +
    "  declared! = second if turn >= 90\n" +
    '  if turn == 1 then\n    own!.decode_image(FIRST) rescue return\n  end\n' +
    '  damage(own!) if turn == 10\n' +
    "  if turn == 90 then\n    own!.decode_image(SECOND) rescue return\n  end\n" +
    "  screen!.fill_sprite({ image = own, position = $.vec2(300.0, 300.0), size = $.vec2(300.0, 300.0) })\n" +
    "  screen!.fill_sprite({ image = declared,\n" +
    "    position = $.vec2(700.0, 300.0), size = $.vec2(300.0, 300.0) })\nend\n");
  await writeFile(path.join(path.dirname(entry), "first.png"), first);
  await writeFile(path.join(path.dirname(entry), "second.png"), second);
  const visit = await site.play(site.build(entry));
  const both = (seen, places) => {
    for (const [x, y, colour] of places) {
      for (const [at, what] of [[x, "decoded"], [x + 400, "declared"]]) {
        check(same(seen.at(at, y), colour), `a picture, ${what}, at ${x}, ${y}`, `${seen.at(at, y)}, not ${colour}`);
      }
    }
  };
  check(await visit.heard("malformed"), "a damaged picture", visit.lines.join("\n"));
  both(await visit.until((picture) => same(picture.at(200, 200), red)),
       [[200, 200, red], [400, 400, red], [400, 200, black], [200, 400, black]]);
  both(await visit.until((picture) => same(picture.at(300, 400), green)),
       [[200, 200, red], [300, 200, green], [300, 400, green], [400, 400, red]]);
  visit.noError("decoded pictures");
  await visit.close();
}

// The camera of ch6 4.2.9 turned by a quarter, so that the world's right is up, and twice as large. The
// places are worked out by hand. The last shape is at what the pointer points at.
async function theCameraTurnsWhatIsDrawn(site) {
  const [red, green, black] = [[230, 40, 60], [40, 200, 90], [0, 0, 0]];
  const visit = await site.play(site.build(await site.program("camera",
    "frame(screen: !Target, scratch: !Scratch)\n  red := $.rgb8(230, 40, 60)\n" +
    "  screen!.set_camera({ position = $.vec2(100.0, 50.0), zoom = 2.0, angle = 1.5707964 as $.Radians })\n" +
    "  screen!.fill_rect({ position = $.vec2(110.0, 60.0), size = $.vec2(20.0, 10.0), paint = red })\n" +
    "  screen!.fill_ellipse({ position = $.vec2(110.0, 0.0), size = $.vec2(20.0, 40.0), paint = red })\n" +
    "  screen!.fill_sprite({ image = $.graphics.debug_image, position = $.vec2(50.0, 50.0),\n" +
    "    size = $.vec2(20.0, 10.0), paint = red })\n" +
    '  screen!.fill_text({ text = "E", font = $.graphics.default_font, font_size = 48.0,\n' +
    "    position = $.vec2(60.0, 80.0), anchor = $.vec2(0.0, 0.0), paint = red })\n" +
    "  at := screen.to_world($.input.pointer_position())\n" +
    "  screen!.fill_rect({ position = at - $.vec2(4.0, 4.0), size = $.vec2(8.0, 8.0),\n" +
    "    paint = $.rgb8(40, 200, 90) })\nend\n")));
  await visit.until((picture) => same(picture.at(670, 320), red));
  await visit.page.mouse.move(1000, 200);
  const seen = await visit.until((picture) => same(picture.at(1000, 200), green));
  const places = [
    [670, 320, red, "the rect"], [661, 301, red, "the rect's corner"], [679, 339, red, "the rect's other corner"],
    [685, 320, black, "beside the rect"], [670, 345, black, "under the rect"],
    [580, 320, red, "the ellipse"], [542, 302, black, "the ellipse's corner"],
    [640, 445, red, "the sprite"], [655, 460, black, "beside the sprite"],
    [1000, 200, green, "what the pointer points at"], [1010, 200, black, "beside that"],
  ];
  for (const [x, y, colour, what] of places) {
    check(same(seen.at(x, y), colour), `a camera has ${what} wrong`, `${seen.at(x, y)}, not ${colour}`);
  }
  // Sideways, the E's stem and where its bars begin lie along the bottom of its box, in 3 of 6 columns,
  // with over half of its 18 pixels, 8 by 8 each.
  let [stem, letter] = [0, 0];
  for (let y = 350; y < 450; y++) {
    for (let x = 690; x < 790; x++) {
      if (!same(seen.at(x, y), red)) continue;
      letter++;
      if (y >= 416) stem++;
    }
  }
  check(letter === 1152 && stem * 2 > letter, "a camera does not turn the text", `${stem} of ${letter}`);
  visit.noError("the camera");
  await visit.close();
}

// ch6 4.3.7.2: what is see-through is mixed with what is under it, and an alpha of 255 is $.rgb8.
async function aColourCanBeSeeThrough(site) {
  const [under, mixed, solid] = [[100, 100, 100], [150, 50, 50], [200, 0, 0]];
  const drawn = (colour, y) =>
    `  screen!.fill_rect({ position = $.vec2(0.0, ${y}.0), size = $.vec2(80.0, 80.0), paint = ${colour} })\n` +
    `  screen!.fill_sprite({ image = $.graphics.debug_image, position = $.vec2(140.0, ${y + 40}.0),\n` +
    `    size = $.vec2(80.0, 80.0), paint = ${colour} })\n` +
    '  screen!.fill_text({ text = "E", font = $.graphics.default_font, font_size = 96.0,\n' +
    `    position = $.vec2(200.0, ${y}.0), anchor = $.vec2(0.0, 0.0), paint = ${colour} })\n`;
  const visit = await site.play(site.build(await site.program("faint",
    "frame(screen: !Target, scratch: !Scratch)\n" +
    "  screen!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.graphics.canvas_size, paint = $.rgb8(100, 100, 100) })\n" +
    drawn("$.rgba8(200, 0, 0, 128)", 0) + drawn("$.rgba8(200, 0, 0, 255)", 100) + drawn("$.rgb8(200, 0, 0)", 200) +
    drawn("$.rgba8(200, 0, 0, 0)", 300) + "end\n")));
  const near = (a, b) => a.every((value, i) => Math.abs(value - b[i]) <= 1);
  const seen = await visit.until((picture) => near(picture.at(40, 40), mixed));
  for (const [x, what] of [[40, "rect"], [120, "sprite's one check"], [160, "sprite's other check"]]) {
    check(near(seen.at(x, 20), mixed), `a see-through ${what} is wrong`, `${seen.at(x, 20)}, not ${mixed}`);
    check(same(seen.at(x, 220), solid), `an opaque ${what} is wrong`, `${seen.at(x, 220)}, not ${solid}`);
  }
  let letter = 0;
  const wrong = [];
  for (let y = 0; y < 80; y++) {
    for (let x = 0; x < 280; x++) {
      const inLetter = same(seen.at(x, y + 200), solid);
      if (x >= 200 && inLetter) letter++;
      if (!near(seen.at(x, y), inLetter ? mixed : under)) wrong.push([x, y, seen.at(x, y)]);
      if (!same(seen.at(x, y + 100), seen.at(x, y + 200))) wrong.push([x, y + 100, seen.at(x, y + 100)]);
      if (!same(seen.at(x, y + 300), under)) wrong.push([x, y + 300, seen.at(x, y + 300)]);
    }
  }
  check(letter === 1152, "the text is not there", String(letter));
  check(wrong.length === 0, "see-through colours show wrong pixels", `${wrong.length}: ${JSON.stringify(wrong.slice(0, 5))}`);
  visit.noError("see-through colours");
  await visit.close();
}

// The triangles, and the outlines of an ellipse and of a sprite, under a camera that shows them twice as
// large, so that a place on the canvas is twice the program's. The places are worked out by hand.
async function trianglesAndOutlinesAreDrawn(site) {
  const [red, magenta, black] = [[230, 40, 60], [255, 0, 255], [0, 0, 0]];
  const visit = await site.play(site.build(await site.program("outlines",
    "frame(screen: !Target, scratch: !Scratch)\n  red := $.rgb8(230, 40, 60)\n" +
    "  screen!.set_camera({ position = $.vec2(320.0, 180.0), zoom = 2.0 })\n" +
    "  screen!.fill_triangle({ point_a = $.vec2(50.0, 50.0), point_b = $.vec2(150.0, 50.0),\n" +
    "    point_c = $.vec2(50.0, 150.0), paint = red })\n" +
    "  screen!.stroke_triangle({ point_a = $.vec2(250.0, 150.0), point_b = $.vec2(350.0, 50.0),\n" +
    "    point_c = $.vec2(250.0, 50.0), thickness = 8.0, paint = red })\n" +
    "  screen!.stroke_ellipse({ position = $.vec2(400.0, 50.0), size = $.vec2(100.0, 60.0),\n" +
    "    thickness = 8.0, paint = red })\n" +
    "  screen!.stroke_sprite({ image = $.graphics.debug_image, position = $.vec2(100.0, 250.0),\n" +
    "    size = $.vec2(64.0, 64.0), thickness = 6.0, paint = red })\n" +
    "  screen!.stroke_sprite({ image = $.graphics.debug_image, position = $.vec2(300.0, 250.0),\n" +
    "    size = $.vec2(64.0, 64.0), thickness = 6.0 })\nend\n")));
  const seen = await visit.until((picture) => same(picture.at(120, 120), red));
  const places = [
    [120, 120, red, "a triangle"], [190, 190, red, "a triangle by its long side"],
    [210, 210, black, "beside a triangle"], [97, 120, black, "left of a triangle"],
    [494, 94, red, "the corner of a triangle's outline"], [490, 90, black, "beyond that corner"],
    [600, 200, red, "the long side of a triangle's outline"], [558, 158, black, "inside a triangle's outline"],
    [800, 160, red, "an ellipse's outline"], [900, 100, red, "the top of an ellipse's outline"],
    [900, 160, black, "inside an ellipse's outline"], [788, 160, black, "beside an ellipse's outline"],
    [136, 500, red, "a sprite's outline"], [133, 433, red, "the corner of a sprite's outline"],
    [131, 431, black, "beyond that round corner"], [200, 500, black, "inside a sprite's outline"],
    [538, 470, magenta, "an outline in the sprite's own image"], [662, 530, magenta, "its other side"],
    [600, 500, black, "inside that outline"],
  ];
  for (const [x, y, colour, what] of places) {
    check(same(seen.at(x, y), colour), `the page has ${what} wrong`, `${seen.at(x, y)}, not ${colour}`);
  }
  visit.noError("the outlines");
  await visit.close();
}

// An image that does not load is a fault before the first frame (ch5 8.4).
async function aPathMayLeaveAFolderAndComeBack(site) {
  const entry = await site.program("mygame",
    'use "../mygame/hud.ludo"\nhud.greet()\nframe(screen: !Target, scratch: !Scratch)\nend\n');
  await copyFile(ROCK, path.join(path.dirname(entry), "rock.png"));
  await writeFile(path.join(path.dirname(entry), "hud.ludo"),
    'extern image rock = "../mygame/rock.png"\npub fn greet()\n  $.print("back")\nend\n');
  const visit = await site.play(site.build(entry));
  check(await visit.heard("back"), "a path back into its own folder does not play", visit.errors.join("\n"));
  await sleep(300);
  visit.noError("a path back into its own folder");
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
  const visit = await site.play(site.build(INVADERS));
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
  await cp(path.join(site.web, address), path.join(site.web, other), { recursive: true });
  const visit = await site.play(address);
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

// A save is loaded file by file, and the folder comes first. A sync that starts between the two
// does not see the save yet and deletes it from the browser, and the next one stores it again: a
// page that is left in between loses it. So each read is made slow here, by others before it.
async function loadingASaveDeletesNothing(site) {
  const address = site.build(await site.program("loaded",
    'extern storage save\nmatch $.storage.read(save) do\n  none then\n    $.print("new here")\n  end\n' +
    '  some(was) then\n    $.print("back again")\n  end\nend\n_ = $.storage.write(save, "x")\n'));
  const visit = await site.play(address, {}, () => {
    const { get, delete: remove } = IDBObjectStore.prototype;
    IDBObjectStore.prototype.get = function (key) {
      for (let i = 0; i < 500; i++) get.call(this, key);
      return get.call(this, key);
    };
    IDBObjectStore.prototype.delete = function (key) {
      if (key.endsWith(".slot")) console.log(`deleted ${key}`);
      return remove.call(this, key);
    };
  });
  check(await visit.heard("new here"), "a first visit found a save", visit.lines.join("\n"));
  await sleep(500);
  await visit.again();
  check(await visit.heard("back again"), "the save is gone", visit.lines.join("\n"));
  await sleep(500);
  check(!visit.lines.some((line) => line.startsWith("deleted")), "loading the save deleted it",
        visit.lines.join("\n"));
  await visit.close();
}

// Written in the very frame that faults, or by a top level that faults, and read by the top
// level of the next visit. The fault leaves the web runner by an exception, after the save.
async function aFaultKeepsTheSave(site) {
  const read = "extern storage save\nwas: ?[]u8 = $.storage.read(save)\n" +
    'match was do\n  none then\n    $.print("nothing yet")\n  end\n' +
    "  some(bytes) then\n    $.print(bytes)\n  end\nend\n";
  const frame = "frame(screen: !Target, scratch: !Scratch)\n";
  const programs = {
    faultframe: `${read}${frame}  $.storage.write(save, "kept") rescue return\n  $.panic("enough")\nend\n`,
    faulttop: `${read}_ = $.storage.write(save, "kept")\n$.panic("enough")\n${frame}end\n`,
  };
  for (const [name, source] of Object.entries(programs)) {
    const visit = await site.play(site.build(await site.program(name, source)));
    check(await visit.heard("nothing yet"), `${name}: a first visit found a save`, visit.errors.join("\n"));
    check((await visit.stopped()).includes("panic: enough"), `${name}: there was no fault`);
    await sleep(500);
    check(visit.exceptions.length === 1, `${name}: not one exception`, visit.exceptions.join("\n"));
    await visit.again();
    check(await visit.heard("kept"), `${name}: the fault lost the save`,
          [...visit.lines, ...visit.errors].join("\n"));
    await visit.close();
  }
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
    const visit = await site.play(address, {}, refuse);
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
  nothingRunsBeforeTheClick,
  invadersPlays,
  rooftopsPlays,
  aPadStartsTheGame,
  theProgramKnowsWhenAPadIsUnplugged,
  mypongPlaysWithTwoPlayers,
  mypongKeepsWhatAVisitLeft,
  mypongPlaysWithAPadAndTheKeyboard,
  mypongFollowsTheMouse,
  mypongIsPlayedThrough,
  thePictureFillsTheTab,
  theGameDoesNotScrollThePage,
  theProgramReadsTheKeyboard,
  theProgramReadsWhatIsTyped,
  theMarkFollowsThePointer,
  theProgramReadsThePointer,
  aClickLocksThePointer,
  aRefusedLockDoesNoHarm,
  thePageAroundLeavesTheLock,
  theLockIsAskedForOneAtATime,
  printingReachesTheConsole,
  theReferenceProgramPlays,
  aGameMayBeInAnyFolder,
  aPathMayLeaveAFolderAndComeBack,
  aSliceShowsNothingOfItsNeighbours,
  aProgramReadsThePixelsOfAnImage,
  aProgramDrawsPixelsOfItsOwn,
  aProgramDecodesPictures,
  theCameraTurnsWhatIsDrawn,
  aColourCanBeSeeThrough,
  trianglesAndOutlinesAreDrawn,
  aTurnIsTakenByTheScreensTime,
  theFirstFrameIsHeard,
  aHiddenTabStopsTheGame,
  aFaultIsShownOverTheGame,
  aBuiltMessageIsShownWhole,
  callsWithoutAnEndAreAFault,
  aFaultIsSilentOnceTheQueueIsOut,
  aFilterIsHeardAndStopAllCutsARelease,
  whatCannotStartSaysWhy,
  aMissingFileSaysSo,
  theBestScoreIsThereAfterAReload,
  twoAddressesKeepTheirSavesApart,
  loadingASaveDeletesNothing,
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
  // A player's browser plays no sound before a click, and Playwright's would.
  const browser = await chromium.launch({ args: ["--autoplay-policy=user-gesture-required"] });
  try {
    const site = new Site(browser, web, server.origin, scratch);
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
