// Temporary: renders only the Display pane, for the new-project tests under
// headless Chrome (tools/nextion-hmi/dev/pane-tests/newproject/drive.mjs).
// Delete with newprojectPreviewTmp.html when the tests are done.
import ReactDOM from "react-dom/client";
import "./index.css";
import "./App.css";
import { DisplayPane } from "./editor/displayEditor/displayPane";

// ?old=1: /api/status answers as a server from before "New project" did.
if (new URLSearchParams(location.search).has("old")) {
  const real = window.fetch.bind(window);
  window.fetch = async (input, init) => {
    const url = typeof input === "string" ? input : input instanceof URL ? input.href : input.url;
    if (url.endsWith("/api/status")) {
      const status = await (await real(input, init)).json();
      delete status.newProject;
      return new Response(JSON.stringify(status), { status: 200, headers: { "Content-Type": "application/json" } });
    }
    return real(input, init);
  };
}

ReactDOM.createRoot(document.getElementById("root")!).render(
  <div className="display-pane-host" style={{ height: "100vh" }}>
    <DisplayPane />
  </div>
);
