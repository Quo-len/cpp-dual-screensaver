// Runs one saver at a time: calls the WebAssembly host every frame and draws its pixels with WebGL.
import { Desktop } from "./desktop.js";


const VERTEX_SHADER = `#version 300 es
out vec2 uv;
void main() {
  vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
  uv = vec2(p.x, 1.0 - p.y);
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}`;

// The savers' 0xAARRGGBB pixels are B, G, R, A bytes in memory.
const FRAGMENT_SHADER = `#version 300 es
precision mediump float;
uniform sampler2D frame;
uniform bool transparent;
in vec2 uv;
out vec4 color;
void main() {
  color = texture(frame, uv).bgra;
  if (!transparent) color.a = 1.0;
}`;

export class Player {
  constructor(ds, canvas) {
    this.ds = ds;
    this.canvas = canvas;
    this.saver = null;
    this.paused = false;
    this.request = 0;
    this.transparent = false;
    this.desktop = new Desktop(ds);
    this.loadedAssets = new Set();
    this.onError = () => {};

    this.gl = canvas.getContext("webgl2", { alpha: true, premultipliedAlpha: true, antialias: false, depth: false });
    if (!this.gl) throw new Error("This page needs WebGL 2, which this browser has turned off or does not support.");
    this.setUpGl();
    canvas.addEventListener("webglcontextlost", (event) => event.preventDefault());
    canvas.addEventListener("webglcontextrestored", () => {
      this.setUpGl();
      if (this.saver) this.restart();
    });
    new ResizeObserver(() => this.resize()).observe(canvas);
  }

  call(name, ...args) {
    return this.ds.ccall(name, "number", args.map(() => "number"), args);
  }

  setUpGl() {
    const gl = this.gl;
    const program = gl.createProgram();
    for (const [type, source] of [
      [gl.VERTEX_SHADER, VERTEX_SHADER],
      [gl.FRAGMENT_SHADER, FRAGMENT_SHADER],
    ]) {
      const shader = gl.createShader(type);
      gl.shaderSource(shader, source);
      gl.compileShader(shader);
      gl.attachShader(program, shader);
    }
    gl.linkProgram(program);
    gl.useProgram(program);
    this.transparentUniform = gl.getUniformLocation(program, "transparent");
    gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
    for (const [name, value] of [
      [gl.TEXTURE_MIN_FILTER, gl.NEAREST],
      [gl.TEXTURE_MAG_FILTER, gl.NEAREST],
      [gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE],
      [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE],
    ]) {
      gl.texParameteri(gl.TEXTURE_2D, name, value);
    }
  }

  async start(saver) {
    this.stop();
    this.saver = saver;
    if (saver.asset && !this.loadedAssets.has(saver.asset)) {
      const response = await fetch(saver.asset);
      if (!response.ok) throw new Error(`Could not download ${saver.asset} (${response.status}).`);
      const bytes = new Uint8Array(await response.arrayBuffer());
      if (!this.loadedAssets.has(saver.asset)) {
        const pointer = this.call("malloc", bytes.length);
        this.ds.HEAPU8.set(bytes, pointer);
        this.call("ds_load_bad_apple", pointer, bytes.length);
        this.loadedAssets.add(saver.asset);
      }
      if (this.saver !== saver) return; // another saver was opened meanwhile
    }
    await this.restart();
  }

  async restart() {
    const saver = this.saver;
    this.transparent = this.call("ds_transparent", saver.id) !== 0;
    if (this.transparent) {
      // Without the screenshot savers fall back to their made-up desktop.
      await this.desktop.load().catch(() => {});
      if (this.saver !== saver) return;
    }
    cancelAnimationFrame(this.request);
    this.fitCanvas();
    this.fitDesktop();
    const seed = crypto.getRandomValues(new Uint32Array(1))[0];
    this.call("ds_start", saver.id, this.canvas.width, this.canvas.height, seed);
    this.running = true;
    this.canvas.classList.toggle("transparent", this.transparent);
    this.renderFrame();
    this.schedule();
  }

  stop() {
    cancelAnimationFrame(this.request);
    this.call("ds_stop");
    this.saver = null;
    this.running = false;
    this.paused = false;
  }

  setPaused(paused) {
    this.paused = paused;
    cancelAnimationFrame(this.request);
    if (this.running) this.schedule();
  }

  schedule() {
    if (this.paused) return;
    this.request = requestAnimationFrame(() => {
      if (this.renderFrame()) this.schedule();
    });
  }

  // Savers draw at CSS resolution; the browser scales the canvas up on high-density screens.
  fitCanvas() {
    const width = Math.max(1, this.canvas.clientWidth);
    const height = Math.max(1, this.canvas.clientHeight);
    if (width === this.canvas.width && height === this.canvas.height) return false;
    this.canvas.width = width;
    this.canvas.height = height;
    return true;
  }

  fitDesktop() {
    if (this.transparent) this.desktop.fit(this.canvas.width, this.canvas.height);
  }

  resize() {
    if (!this.running || !this.fitCanvas()) return;
    this.fitDesktop();
    this.call("ds_resize", this.canvas.width, this.canvas.height);
    this.renderFrame();
  }

  renderFrame() {
    let pixels;
    try {
      pixels = this.call("ds_frame");
    } catch (error) {
      this.running = false;
      this.onError(error);
      return false;
    }
    if (pixels) this.draw(pixels);
    return true;
  }

  draw(pixels) {
    const gl = this.gl;
    const { width, height } = this.canvas;
    // HEAPU8 is replaced whenever WebAssembly memory grows, so read it anew every frame.
    const bytes = this.ds.HEAPU8.subarray(pixels, pixels + width * height * 4);
    gl.viewport(0, 0, width, height);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, width, height, 0, gl.RGBA, gl.UNSIGNED_BYTE, bytes);
    gl.uniform1i(this.transparentUniform, this.transparent);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
  }
}
