// Extension: repository-overview
// Repository overview canvas with project status and quick actions
//
// extension.json declares this canvas and its actions, so the canvas is listed
// without starting this process; the process starts when the canvas is first
// opened. This entry point registers the canvas from that same declaration, so
// the two cannot drift apart: declare the canvas's actions and input schemas in
// extension.json, and add a handler below for each declared action. To add
// another canvas, declare it in extension.json and register it with its own
// createCanvas call below; every declared canvas must be registered.
// extension.json accepts only the $schema, schemaVersion, version, initialization,
// tools, canvases, and commands fields; any other field turns on-demand loading
// off.
//
// This single-file skeleton is a starting point. For more complex canvases
// (multiple actions with non-trivial logic, shared state, a custom renderer,
// etc.) prefer splitting things out: move each action handler into its own
// function, extract `open`/`onClose` into helpers, and pull large units
// (renderer assets, schema definitions, shared utilities) into sibling files
// imported from this entry point. Keep extension.mjs focused on wiring.

import { execFile } from "node:child_process";
import { createServer } from "node:http";
import { promisify } from "node:util";
import { joinSession, createCanvas } from "@microsoft/copilot-sdk/extension";
import manifest from "./extension.json" with { type: "json" };

const execFileAsync = promisify(execFile);
const servers = new Map();

async function getRepositoryStatus(workingDirectory) {
    const cwd = workingDirectory;
    if (!cwd) {
        return { branch: "Unknown", commit: "Unknown", changedFiles: 0, status: "Workspace unavailable" };
    }

    try {
        const [{ stdout: branch }, { stdout: commit }, { stdout: status }] = await Promise.all([
            execFileAsync("git", ["branch", "--show-current"], { cwd }),
            execFileAsync("git", ["rev-parse", "--short", "HEAD"], { cwd }),
            execFileAsync("git", ["status", "--porcelain"], { cwd }),
        ]);
        const changedFiles = status.split(/\r?\n/).filter(Boolean).length;
        return {
            branch: branch.trim() || "Detached HEAD",
            commit: commit.trim() || "Unknown",
            changedFiles,
            status: changedFiles === 0 ? "Clean working tree" : `${changedFiles} changed file${changedFiles === 1 ? "" : "s"}`,
        };
    } catch {
        return { branch: "Unknown", commit: "Unknown", changedFiles: 0, status: "Git status unavailable" };
    }
}

function escapeHtml(value) {
    return String(value)
        .replaceAll("&", "&amp;")
        .replaceAll("<", "&lt;")
        .replaceAll(">", "&gt;")
        .replaceAll('"', "&quot;");
}

function renderHtml(status) {
    const branch = escapeHtml(status.branch);
    const commit = escapeHtml(status.commit);
    const statusText = escapeHtml(status.status);
    const changedFiles = escapeHtml(status.changedFiles);

    return `<!doctype html>
<html>
  <head>
    <meta charset="utf-8" />
    <meta name="theme-color" content="#0f172a" />
    <title>Repository Overview</title>
    <style>
      :root { --status-bar-color: #0f172a; }
      body {
        margin: 0;
        background: var(--background-color-default, #0f172a);
        color: var(--text-color-default, #e5e7eb);
        font-family: var(--font-sans, system-ui, sans-serif);
      }
      main { max-width: 760px; margin: 0 auto; padding: 28px 24px 40px; }
      header { display: flex; align-items: center; justify-content: space-between; gap: 16px; }
      h1 { margin: 0; font-size: var(--text-title-large, 26px); }
      button {
        border: 1px solid var(--border-color-default, #475569);
        border-radius: 8px;
        background: var(--background-color-muted, #1e293b);
        color: inherit;
        padding: 8px 12px;
        cursor: pointer;
      }
      .grid { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 12px; margin-top: 20px; }
      .card {
        border: 1px solid var(--border-color-default, #334155);
        border-radius: 12px;
        background: var(--background-color-muted, #111827);
        padding: 16px;
      }
      .wide { grid-column: 1 / -1; }
      .label { color: var(--text-color-muted, #94a3b8); font-size: 12px; text-transform: uppercase; letter-spacing: .08em; }
      .value { margin-top: 8px; font-size: 18px; font-weight: 600; overflow-wrap: anywhere; }
      code { font-family: var(--font-mono, monospace); }
      @media (max-width: 560px) { .grid { grid-template-columns: 1fr; } .wide { grid-column: auto; } }
    </style>
  </head>
  <body>
    <main>
      <header>
        <h1>Repository Overview</h1>
        <button id="refresh" type="button">Refresh</button>
      </header>
      <section class="grid" aria-live="polite">
        <article class="card"><div class="label">Project</div><div class="value">woci-woci-os</div></article>
        <article class="card"><div class="label">Platform</div><div class="value">ESP-IDF · LVGL</div></article>
        <article class="card"><div class="label">Branch</div><div class="value"><code>${branch}</code></div></article>
        <article class="card"><div class="label">Commit</div><div class="value"><code>${commit}</code></div></article>
        <article class="card wide"><div class="label">Working tree</div><div class="value">${statusText}</div></article>
        <article class="card wide"><div class="label">Changed files</div><div class="value">${changedFiles}</div></article>
      </section>
    </main>
    <script>
      document.querySelector("#refresh").addEventListener("click", async () => {
        const button = document.querySelector("#refresh");
        button.disabled = true;
        try { await fetch("/refresh", { method: "POST" }); location.reload(); }
        finally { button.disabled = false; }
      });
    </script>
  </body>
</html>`;
}

async function startServer(instanceId, workingDirectory) {
    const server = createServer((req, res) => {
        void (async () => {
            if (req.method === "POST" && req.url === "/refresh") {
                const status = await getRepositoryStatus(workingDirectory);
                res.setHeader("Content-Type", "application/json; charset=utf-8");
                res.end(JSON.stringify(status));
                return;
            }
            const status = await getRepositoryStatus(workingDirectory);
            res.setHeader("Content-Type", "text/html; charset=utf-8");
            res.end(renderHtml(status));
        })();
    });
    await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
    const address = server.address();
    const port = typeof address === "object" && address ? address.port : 0;
    return { server, url: `http://127.0.0.1:${port}/` };
}

const actionHandlers = {
    refresh: async (ctx) => getRepositoryStatus(ctx.workingDirectory),
};

const [declaration] = manifest.canvases;

await joinSession({
    canvases: { definitions: [
        createCanvas({
            ...declaration,
            actions: declaration.actions?.map((action) => {
                const handler = Object.hasOwn(actionHandlers, action.name)
                    ? actionHandlers[action.name]
                    : undefined;
                if (typeof handler !== "function") {
                    throw new Error(`No handler for action "${action.name}" declared in extension.json`);
                }
                return { ...action, handler };
            }),
            // Called when the agent or host opens the canvas. We boot a local
            // HTTP server on an ephemeral port and hand its URL back to the
            // host so it can render the canvas. Re-opens with the same
            // instanceId reuse the existing server. Use `ctx.session` to
            // interact with the session (for example `ctx.session.on(...)`).
            open: async (ctx) => {
                let entry = servers.get(ctx.instanceId);
                if (!entry) {
                    entry = await startServer(ctx.instanceId, ctx.workingDirectory);
                    servers.set(ctx.instanceId, entry);
                }
                return {
                    title: declaration.displayName,
                    url: entry.url,
                };
            },
            // Tear the per-instance server down when the canvas is closed so
            // ports are not leaked across the lifetime of the extension.
            onClose: async (ctx) => {
                const entry = servers.get(ctx.instanceId);
                if (entry) {
                    servers.delete(ctx.instanceId);
                    await new Promise((resolve) => entry.server.close(() => resolve()));
                }
            },
        }),
    ] },
});
