// The Windows desktop shown behind savers that draw over it: a screenshot taken in a clean
// Windows Sandbox, and where its windows are, so savers can walk on them and cut pieces out.

const IMAGE = "desktop.webp";
const WIDTH = 1920;
const HEIGHT = 1080;
const TASKBAR_TOP = 1032;
const WINDOWS = [
  [197, 70, 1083, 583], // File Explorer
  [1137, 150, 1813, 643], // Task Manager
  [337, 640, 1083, 963], // Command Prompt
  [1257, 700, 1720, 993], // Character Map
];

export class Desktop {
  constructor(ds) {
    this.ds = ds;
    this.image = null;
    this.size = "";
  }

  async load() {
    if (this.image) return;
    const image = new Image();
    image.src = IMAGE;
    await image.decode();
    this.image = image;
  }

  // Hands the savers the desktop as #canvas.transparent shows it: covering the canvas, with
  // the taskbar at the bottom (background: center bottom / cover).
  fit(width, height) {
    if (!this.image || this.size === `${width}x${height}`) return;
    this.size = `${width}x${height}`;
    const scale = Math.max(width / WIDTH, height / HEIGHT);
    const left = (width - WIDTH * scale) / 2;
    const top = height - HEIGHT * scale;

    const context = new OffscreenCanvas(width, height).getContext("2d");
    context.imageSmoothingQuality = "high";
    context.drawImage(this.image, left, top, WIDTH * scale, HEIGHT * scale);
    const { data } = context.getImageData(0, 0, width, height);

    const call = (name, ...args) => this.ds.ccall(name, "number", args.map(() => "number"), args);
    const pixels = call("ds_desktop_begin", width, height);
    this.ds.HEAPU8.set(data, pixels);
    for (const [l, t, r, b] of WINDOWS) {
      call("ds_desktop_window", ...[left + l * scale, top + t * scale, left + r * scale, top + b * scale].map(Math.round));
    }
    call("ds_desktop_end", Math.round(top + TASKBAR_TOP * scale));
  }
}
