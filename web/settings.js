// The savers' settings: values live in localStorage under the same keys the desktop app uses,
// and the controls are built from the catalog.

const STORAGE_KEY = "dualsaver.settings";

export class Settings {
  constructor(ds, savers) {
    this.ds = ds;
    this.values = {};
    try {
      this.values = JSON.parse(localStorage.getItem(STORAGE_KEY)) ?? {};
    } catch {
      // Storage is blocked or damaged: start from the defaults.
    }
    for (const setting of savers.flatMap((saver) => saver.settings)) {
      if (typeof this.values[setting.key] === "number") this.apply(setting, this.values[setting.key]);
    }
  }

  get(setting) {
    const value = this.values[setting.key];
    return typeof value === "number" ? value : setting.default;
  }

  // Returns true when the running saver must restart to show the change.
  apply(setting, value) {
    return this.ds.ccall("ds_set", "number", ["string", "number"], [setting.key, value]) !== 0;
  }

  set(setting, value) {
    this.values[setting.key] = value;
    this.save();
    return this.apply(setting, value);
  }

  reset(settings) {
    for (const setting of settings) {
      delete this.values[setting.key];
      this.apply(setting, setting.default);
    }
    this.save();
  }

  save() {
    try {
      localStorage.setItem(STORAGE_KEY, JSON.stringify(this.values));
    } catch {
      // Storage is blocked: the change lasts until the page closes.
    }
  }
}

function buildInput(setting, value) {
  if (setting.choices.length > 0) {
    const select = document.createElement("select");
    setting.choices.forEach((name, index) => select.add(new Option(name, index)));
    select.value = value;
    return select;
  }
  const input = document.createElement("input");
  if (setting.type === "bool") {
    input.type = "checkbox";
    input.checked = value !== 0;
  } else {
    input.type = "range";
    input.min = setting.min;
    input.max = setting.max;
    input.step = setting.step;
    input.value = value;
  }
  return input;
}

// Fills `container` with one control per setting; onChange(setting, value) runs on every edit.
export function buildControls(container, saver, settings, onChange) {
  container.replaceChildren();
  if (saver.note) {
    const note = document.createElement("p");
    note.className = "note";
    note.textContent = saver.note;
    container.append(note);
  }
  if (saver.settings.length === 0) {
    const empty = document.createElement("p");
    empty.className = "note";
    empty.textContent = "This screensaver has no settings.";
    container.append(empty);
  }
  for (const setting of saver.settings) {
    const value = settings.get(setting);
    const input = buildInput(setting, value);
    const row = document.createElement("label");
    row.className = `setting ${input.type}`;

    const name = document.createElement("span");
    name.className = "setting-name";
    name.textContent = setting.label;
    row.append(name);

    const output = document.createElement("output");
    if (input.type === "range") {
      output.textContent = value.toFixed(setting.precision);
      row.append(output);
    }
    row.append(input);
    // Some descriptions only number the choices, which the dropdown already names.
    if (setting.description && !(setting.choices.length > 0 && setting.description.startsWith("0 = "))) {
      const description = document.createElement("small");
      description.textContent = setting.description;
      row.append(description);
    }

    input.addEventListener("input", () => {
      const next = input.type === "checkbox" ? Number(input.checked) : Number(input.value);
      output.textContent = next.toFixed(setting.precision);
      onChange(setting, next);
    });
    container.append(row);
  }
}
