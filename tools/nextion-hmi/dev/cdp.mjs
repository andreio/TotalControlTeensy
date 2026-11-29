// Minimal Chrome DevTools Protocol driver (Node >= 22, no dependencies).
import { spawn } from "node:child_process";
import { writeFileSync } from "node:fs";
export async function launch(url, profile, size = [1700, 1000]) {
  // A port nobody answers on: a Chrome left over from an earlier run may hold one on 127.0.0.1
  // while ours binds [::1], and the tab list below would then be that other browser's.
  let port;
  for (let i = 0; i < 20; i++) {
    port = 9333 + Math.floor(Math.random() * 500);
    try { await fetch(`http://127.0.0.1:${port}/json/version`, { signal: AbortSignal.timeout(300) }); } catch { break; }
  }
  const chrome = spawn("/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
    ["--headless=new", "--disable-gpu", `--remote-debugging-port=${port}`, `--user-data-dir=${profile}`,
     `--window-size=${size[0]},${size[1]}`, "--hide-scrollbars", "about:blank"], { stdio: "ignore" });
  let target;
  for (let i = 0; i < 50; i++) {
    try { target = (await (await fetch(`http://127.0.0.1:${port}/json`)).json()).find((t) => t.type === "page"); if (target) break; } catch {}
    await new Promise((r) => setTimeout(r, 200));
  }
  const ws = new WebSocket(target.webSocketDebuggerUrl);
  await new Promise((r) => (ws.onopen = r));
  let id = 0; const pending = new Map(); const logs = [];
  ws.onmessage = (m) => {
    const d = JSON.parse(m.data);
    if (d.id && pending.has(d.id)) { pending.get(d.id)(d); pending.delete(d.id); }
    if (d.method === "Runtime.consoleAPICalled") logs.push(d.params.args.map((a) => a.value ?? a.description).join(" "));
    if (d.method === "Runtime.exceptionThrown") logs.push("EXCEPTION " + d.params.exceptionDetails.text + " " + (d.params.exceptionDetails.exception?.description ?? ""));
    if (d.method === "Page.javascriptDialogOpening") send("Page.handleJavaScriptDialog", { accept: true });
  };
  const send = (method, params = {}) => new Promise((resolve) => { pending.set(++id, resolve); ws.send(JSON.stringify({ id, method, params })); });
  await send("Page.enable"); await send("Runtime.enable");
  await send("Page.navigate", { url });
  const page = {
    logs,
    sleep: (ms) => new Promise((r) => setTimeout(r, ms)),
    async eval(expression) { const r = await send("Runtime.evaluate", { expression, returnByValue: true, awaitPromise: true }); return r.result?.result?.value; },
    async waitFor(expression, timeout = 15000) { const t = Date.now(); while (Date.now() - t < timeout) { const v = await page.eval(expression); if (v) return v; await page.sleep(200); } throw new Error("timeout waiting for " + expression); },
    async mouse(type, x, y, extra = {}) { await send("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount: 1, ...extra }); },
    async click(x, y, extra) { await page.mouse("mousePressed", x, y, extra); await page.mouse("mouseReleased", x, y, extra); },
    async drag(x1, y1, x2, y2) { await page.mouse("mousePressed", x1, y1); for (let i = 1; i <= 8; i++) await page.mouse("mouseMoved", x1 + ((x2 - x1) * i) / 8, y1 + ((y2 - y1) * i) / 8); await page.mouse("mouseReleased", x2, y2); },
    async rect(js) { return page.eval(`(() => { const e = ${js}; if (!e) return null; const r = e.getBoundingClientRect(); return { x: r.x, y: r.y, w: r.width, h: r.height }; })()`); },
    async clickEl(js) { const r = await page.rect(js); if (!r) throw new Error("no element: " + js); await page.click(r.x + r.w / 2, r.y + r.h / 2); },
    async type(text) { await send("Input.insertText", { text }); },
    async key(key, modifiers = 0, code) { for (const type of ["keyDown", "keyUp"]) await send("Input.dispatchKeyEvent", { type, key, code: code ?? key, modifiers, windowsVirtualKeyCode: { ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40, z: 90, a: 65, s: 83 }[key] }); },
    async shot(file) { const r = await send("Page.captureScreenshot", { format: "png" }); writeFileSync(file, Buffer.from(r.result.data, "base64")); },
    async close() { ws.close(); chrome.kill(); },
  };
  return page;
}
