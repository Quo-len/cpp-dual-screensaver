// The page: gallery, #/screensaver/<name> links and the controls around the running saver.
import { Player } from "./player.js";
import { Settings, buildControls } from "./settings.js";

const HUD_HIDE_MS = 2500;
const POINTER_JITTER_PX = 4; // a mouse at rest can still report tiny moves
const $ = (id) => document.getElementById(id);

let catalog = { categories: [], savers: [] };
let player;
let settings;
let category = -1; // -1: all
let hudTimer = 0;
let pointer = { x: 0, y: 0 }; // where it was when it last showed the controls
let galleryScroll = 0;

// Category names come in capitals for the desktop settings window.
const categoryName = (index) =>
  catalog.categories[index].toLowerCase().replace(/(^|\s)\w/g, (letter) => letter.toUpperCase());

// ---------------------------------------------------------------- gallery

function matches(saver, query) {
  if (category !== -1 && saver.category !== category) return false;
  return [saver.name, saver.code, saver.description, ...saver.aliases].some((text) => text.toLowerCase().includes(query));
}

function renderGallery() {
  const query = $("search").value.trim().toLowerCase();
  const cards = catalog.savers.filter((saver) => matches(saver, query)).map((saver) => {
    const card = document.createElement("a");
    card.className = "card";
    card.href = `#/screensaver/${saver.code}`;
    const tag = document.createElement("span");
    tag.className = "tag";
    tag.textContent = categoryName(saver.category);
    const name = document.createElement("h2");
    name.textContent = saver.name;
    const description = document.createElement("p");
    description.textContent = saver.description;
    card.append(tag, name, description);
    return card;
  });
  $("grid").replaceChildren(...cards);
  $("status").textContent = cards.length ? "" : "No screensavers match your search.";
}

function renderCategories() {
  const buttons = [-1, ...catalog.categories.keys()].map((index) => {
    const button = document.createElement("button");
    button.type = "button";
    button.textContent = index === -1 ? "All" : categoryName(index);
    button.setAttribute("aria-pressed", index === category);
    button.addEventListener("click", () => {
      category = index;
      for (const other of buttons) other.setAttribute("aria-pressed", other === button);
      renderGallery();
    });
    return button;
  });
  $("categories").replaceChildren(...buttons);
}

function launchRandom() {
  const saver = catalog.savers[Math.floor(Math.random() * catalog.savers.length)];
  location.hash = `#/screensaver/${saver.code}`;
}

// ---------------------------------------------------------------- player

function showHud() {
  $("player").classList.remove("idle");
  clearTimeout(hudTimer);
  hudTimer = setTimeout(() => {
    // The settings go too, so changes can be watched on the bare saver, but not under the pointer.
    if (!$("settings").matches(":hover")) $("player").classList.add("idle");
  }, HUD_HIDE_MS);
}

function onPointerMove({ clientX: x, clientY: y }) {
  if (Math.hypot(x - pointer.x, y - pointer.y) < POINTER_JITTER_PX) return;
  pointer = { x, y };
  showHud();
}

function showSettings(visible) {
  $("settings").hidden = !visible;
  showHud();
}

function setPaused(paused) {
  player.setPaused(paused);
  $("pause").textContent = paused ? "Resume" : "Pause";
}

function fillSettings(saver) {
  buildControls($("settings-body"), saver, settings, (setting, value) => {
    if (settings.set(setting, value) && player.running) player.restart();
  });
  $("reset-settings").hidden = saver.settings.length === 0;
}

function toggleFullscreen() {
  const change = document.fullscreenElement ? document.exitFullscreen() : $("player").requestFullscreen();
  change.catch(() => {}); // refused by the browser: stay as we are
}

async function openSaver(saver) {
  if (!$("home").hidden) galleryScroll = window.scrollY;
  $("home").hidden = true;
  $("player").hidden = false;
  document.title = `${saver.name} | DualSaver`;
  $("saver-name").textContent = saver.name;
  $("saver-category").textContent = saver.note ?? categoryName(saver.category);
  $("player-status").textContent = saver.asset ? "Loading…" : "";
  $("pause").textContent = "Pause";
  fillSettings(saver);
  showSettings(false);
  try {
    await player.start(saver);
    if (player.saver === saver) $("player-status").textContent = "";
  } catch (error) {
    if (player.saver === saver) $("player-status").textContent = error.message;
  }
}

function closeSaver() {
  player.stop();
  if (document.fullscreenElement) document.exitFullscreen().catch(() => {});
  $("player").hidden = true;
  if ($("home").hidden) {
    $("home").hidden = false;
    window.scrollTo(0, galleryScroll);
  }
  document.title = "DualSaver | Screensavers in your browser";
}

function route() {
  const code = location.hash.match(/^#\/screensaver\/([\w-]+)$/)?.[1].toLowerCase();
  const saver = catalog.savers.find((s) => s.code === code) ?? catalog.savers.find((s) => s.aliases.includes(code));
  if (saver) openSaver(saver);
  else closeSaver();
}

function onKey(event) {
  if ($("player").hidden) return;
  showHud();
  if (event.ctrlKey || event.metaKey || event.altKey) return;
  if (event.key === "Escape") {
    if (!$("settings").hidden) showSettings(false);
    else location.hash = "";
    return;
  }
  // Leave typing, sliders and Space on a focused button to the browser.
  if (event.target.closest(event.key === " " ? "input, select, button" : "input, select")) return;
  const actions = {
    s: () => showSettings($("settings").hidden),
    f: toggleFullscreen,
    " ": () => setPaused(!player.paused),
  };
  const action = actions[event.key.toLowerCase()];
  if (!action) return;
  event.preventDefault();
  action();
}

function bindControls() {
  history.scrollRestoration = "manual"; // closeSaver returns to the same place in the gallery
  $("search").addEventListener("input", renderGallery);
  $("random").addEventListener("click", launchRandom);
  $("back").addEventListener("click", () => (location.hash = ""));
  $("pause").addEventListener("click", () => setPaused(!player.paused));
  $("fullscreen").addEventListener("click", toggleFullscreen);
  $("open-settings").addEventListener("click", () => showSettings($("settings").hidden));
  $("close-settings").addEventListener("click", () => showSettings(false));
  $("reset-settings").addEventListener("click", () => {
    settings.reset(player.saver.settings);
    fillSettings(player.saver);
    if (player.running) player.restart();
  });
  $("player").addEventListener("pointermove", onPointerMove);
  $("player").addEventListener("pointerdown", showHud);
  document.addEventListener("keydown", onKey);
  window.addEventListener("hashchange", route);
}

async function main() {
  try {
    const { default: createDualSaver } = await import("./dualsaver.mjs");
    const ds = await createDualSaver();
    catalog = JSON.parse(ds.ccall("ds_catalog", "string", [], []));
    player = new Player(ds, $("canvas"));
    settings = new Settings(ds, catalog.savers);
  } catch (error) {
    console.error(error);
    $("status").textContent =
      error instanceof WebAssembly.CompileError
        ? "This browser is too old to run the screensavers: it lacks WebAssembly SIMD."
        : `The screensavers could not start. ${error.message}`;
    return;
  }
  player.onError = (error) => {
    console.error(error);
    $("player-status").textContent = "This screensaver stopped working. Reload the page to try again.";
  };
  $("saver-count").textContent = catalog.savers.length;
  $("random").disabled = false;
  bindControls();
  renderCategories();
  renderGallery();
  route();
}

main();
