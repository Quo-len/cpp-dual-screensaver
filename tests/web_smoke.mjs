// Runs every saver of the browser build in Node: node web_smoke.mjs <site dir> [--bench]
// The default checks that each one draws, survives a resize and stops; --bench prints the
// average and 95th percentile frame time at 1920x1080 instead.
import { readFileSync } from "node:fs";
import { join, resolve } from "node:path";
import { pathToFileURL } from "node:url";

const site = resolve(process.argv[2]);
const bench = process.argv.includes("--bench");
const { default: createDualSaver } = await import(pathToFileURL(join(site, "dualsaver.mjs")).href);
const ds = await createDualSaver();
const call = (name, ...args) => ds.ccall(name, "number", args.map(() => "number"), args);

const { categories, savers } = JSON.parse(ds.UTF8ToString(call("ds_catalog")));
const badApple = readFileSync(join(site, "bad_apple.bin"));
const ptr = call("malloc", badApple.length);
ds.HEAPU8.set(badApple, ptr);
call("ds_load_bad_apple", ptr, badApple.length);

// Every frame is 33 ms after the last one, however fast this runs.
let clock = 1000000;
// A plain desktop with one window, for the savers that draw over it.
function setDesktop(width, height) {
  const pixels = call("ds_desktop_begin", width, height);
  ds.HEAPU8.fill(120, pixels, pixels + width * height * 4);
  call("ds_desktop_window", width >> 2, height >> 2, width >> 1, height >> 1);
  call("ds_desktop_end", height - 40);
}

let failures = 0;
const fail = (saver, what) => {
  failures++;
  console.log(`FAIL ${saver.code}: ${what}`);
};

function renderFrames(count, width, height) {
  const times = [];
  let drew = false;
  for (let i = 0; i < count; i++) {
    call("ds_test_clock", (clock += 33));
    const start = performance.now();
    const pixels = call("ds_frame");
    times.push(performance.now() - start);
    if (!pixels || drew) continue;
    const view = new Uint32Array(ds.HEAPU8.buffer, pixels, width * height);
    drew = view.some((p) => (p & 0xffffff) !== 0);
  }
  return { times, drew };
}

if (savers.length === 0 || categories.length === 0) fail({ code: "catalog" }, "is empty");
for (const saver of savers) {
  try {
    setDesktop(...(bench ? [1920, 1080] : [1280, 720]));
    if (bench) {
      call("ds_start", saver.id, 1920, 1080, 1);
      renderFrames(15, 1920, 1080);
      const times = renderFrames(60, 1920, 1080).times.sort((a, b) => a - b);
      const avg = times.reduce((a, b) => a + b) / times.length;
      console.log(`${saver.code.padEnd(16)} avg ${avg.toFixed(2).padStart(6)} ms  p95 ${times[56].toFixed(2).padStart(6)} ms${avg > 16.67 ? "  SLOW" : ""}`);
    } else {
      if (!call("ds_start", saver.id, 1280, 720, 1)) fail(saver, "did not start");
      if (!renderFrames(90, 1280, 720).drew) fail(saver, "drew nothing");
      setDesktop(500, 900);
      call("ds_resize", 500, 900);
      if (!renderFrames(90, 500, 900).drew) fail(saver, "drew nothing after a resize");
    }
    call("ds_stop");
  } catch (error) {
    fail(saver, error.stack ?? error);
  }
}
console.log(`${savers.length} savers, ${failures} failures, ${(ds.HEAPU8.length / 1048576).toFixed(0)} MB WASM memory`);
process.exit(failures ? 1 : 0);
