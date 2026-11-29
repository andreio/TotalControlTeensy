// The React component, as a palette would use it.
import { createRoot } from "react-dom/client";
import { flushSync } from "react-dom";
import { BlockArt } from "@art/BlockArt";
import { BlockKind, DRAWABLE_KINDS, Theme, defaultLook, statesOf } from "@art/index";

export function componentSection(theme: Theme): void {
  const host = document.createElement("div");
  document.getElementById("g")!.append(host);
  const size = (kind: BlockKind): [number, number] =>
    kind === "header" || kind === "banner" ? [240, 32] : kind === "dialog" ? [240, 136] : kind === "pager" ? [120, 24] : kind === "list" || kind === "slider" || kind === "segmented" ? [200, 40] : [120, 40];
  flushSync(() =>
    createRoot(host).render(
      <div style={{ display: "grid", gridTemplateColumns: "repeat(3, max-content)", gap: 12, padding: 12, background: "#0f172a", borderRadius: 8 }}>
        {DRAWABLE_KINDS.map((kind) => {
          const [width, height] = size(kind);
          const states = statesOf(kind);
          return (
            <div key={kind} style={{ display: "flex", flexDirection: "column", gap: 4 }}>
              <BlockArt request={{ kind, look: defaultLook(kind, theme), theme, state: states.includes("on") ? "on" : "normal", width, height, value: 0.6 }} display />
              <span style={{ color: "#94a3b8" }}>{kind}</span>
            </div>
          );
        })}
      </div>,
    ),
  );
}
