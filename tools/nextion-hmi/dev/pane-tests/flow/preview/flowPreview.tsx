// Temporary: renders only the Display pane, for the flow tests under headless
// Chrome (tools/nextion-hmi/dev/pane-tests/flow/drive.mjs). Delete with
// flowPreviewTmp.html when the tests are done.
import ReactDOM from "react-dom/client";
import "./index.css";
import "./App.css";
import { DisplayPane } from "./editor/displayEditor/displayPane";

// window.__flowFirmware, set by the driver, answers GET /api/firmware (and says
// so in /api/status) in place of a server that has the endpoint; without it
// the requests go to the server.
const real = window.fetch.bind(window);
window.fetch = async (input, init) => {
  const url = typeof input === "string" ? input : input instanceof URL ? input.href : input.url;
  const fixture = (window as unknown as { __flowFirmware?: unknown }).__flowFirmware;
  if (fixture !== undefined && url.endsWith("/api/firmware")) {
    return new Response(JSON.stringify(fixture), { status: 200, headers: { "Content-Type": "application/json" } });
  }
  if (fixture !== undefined && url.endsWith("/api/status")) {
    const status = await (await real(input, init)).json();
    return new Response(JSON.stringify({ ...status, firmware: true }), { status: 200, headers: { "Content-Type": "application/json" } });
  }
  return real(input, init);
};

ReactDOM.createRoot(document.getElementById("root")!).render(
  <div className="display-pane-host" style={{ height: "100vh" }}>
    <DisplayPane />
  </div>
);
