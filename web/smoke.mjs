// Node smoke test: load the WASM engine exactly like the browser page does,
// feed it the Data/ directory + a .IN case, and print the main results so we
// can confirm the web build matches the native CLI.
//
//   node web/smoke.mjs "DLL test/TEST_1.IN"
import { readFileSync, readdirSync, statSync } from "node:fs";
import { join, resolve, relative } from "node:path";
import { fileURLToPath } from "node:url";

const here = fileURLToPath(new URL(".", import.meta.url));
const repo = resolve(here, "..");
const inPath = process.argv[2] || "DLL test/TEST_1.IN";

const { default: createScapModule } = await import(join(here, "scap_app.js"));
const Module = await createScapModule();
const runJson = Module.cwrap("scap_run_json", "number", ["string", "number", "string"]);
const freePtr = Module.cwrap("scap_free", null, ["number"]);

// Mirror the repository Data/ folder into the in-memory FS at /data.
Module.FS.mkdir("/data");
const dataRoot = join(repo, "Data");
const mkdirp = (p) => {
  const parts = p.split("/").filter(Boolean);
  let cur = "";
  for (const part of parts) {
    cur += "/" + part;
    try { Module.FS.mkdir(cur); } catch {}
  }
};
const copyDir = (abs) => {
  for (const name of readdirSync(abs)) {
    const full = join(abs, name);
    const st = statSync(full);
    const rel = relative(dataRoot, full);
    if (st.isDirectory()) { mkdirp("/data/" + rel); copyDir(full); }
    else Module.FS.writeFile("/data/" + rel, new Uint8Array(readFileSync(full)));
  }
};
copyDir(dataRoot);

const inputText = readFileSync(join(repo, inPath), "utf8");
const isXml = inPath.toLowerCase().endsWith(".xml") ? 1 : 0;
const ptr = runJson(inputText, isXml, "/data");
const json = Module.UTF8ToString(ptr);
freePtr(ptr);

const run = JSON.parse(json);
console.log("ok:", run.ok);
const want = ["MAXIMUM TAKE-OFF WEIGHT", "V2 (IAS)", "VR (IAS)",
              "FIELD LENGTH LIMITED WEIGHT", "WEIGHT LIMITED BY FSG",
              "WEIGHT LIMITED BY SSG"];
const rows = (run.mainResults || []).filter((r) => want.includes(r.label));
for (const r of rows) console.log(`  ${r.label.padEnd(34)} -> ${r.value}`);
if (run.diagnostics && run.diagnostics.length)
  console.log("diagnostics:", run.diagnostics.length);
