const state = {
  moduleReady: false,
  dataDirLoaded: false,
  inputText: null,
  inputName: null,
  isXml: false,
  lastRun: null, // parsed JSON from scap_run_json
};

const elements = {
  dataDirInput: document.getElementById("dataDirInput"),
  dataDirCount: document.getElementById("dataDirCount"),
  inputFile: document.getElementById("inputFile"),
  inputName: document.getElementById("inputName"),
  inputFormat: document.getElementById("inputFormat"),
  inputCases: document.getElementById("inputCases"),
  statusDot: document.getElementById("statusDot"),
  statusText: document.getElementById("statusText"),
  output: document.getElementById("output"),
  resultBadge: document.getElementById("resultBadge"),
  runButton: document.getElementById("runButton"),
  inspectInputButton: document.getElementById("inspectInputButton"),
  exportTextButton: document.getElementById("exportTextButton"),
  exportXmlButton: document.getElementById("exportXmlButton"),
  clearButton: document.getElementById("clearButton"),
};

let Module = null;
let callScapRunJson = null;
let callScapParseInputJson = null;
let callScapFree = null;

function setStatus(message, kind = "warn") {
  elements.statusText.textContent = message;
  elements.statusDot.className = `status-dot ${kind}`;
}

function setBadge(message, kind = "muted") {
  elements.resultBadge.textContent = message;
  elements.resultBadge.className = `badge ${kind}`;
}

function updateButtons() {
  const hasInput = !!state.inputText;
  elements.runButton.disabled = !hasInput || !state.moduleReady;
  elements.inspectInputButton.disabled = !hasInput || !state.moduleReady;
  elements.exportTextButton.disabled = !state.lastRun || !state.lastRun.ok;
  elements.exportXmlButton.disabled = !state.lastRun || !state.lastRun.ok;
}

// --- WebAssembly module bootstrap -----------------------------------------

async function initModule() {
  if (typeof createScapModule !== "function") {
    setStatus("WebAssembly module not found. Build it first (see web/README.md).", "error");
    elements.output.textContent =
      "scap_app.js / scap_app.wasm are missing.\n\n" +
      "Build them with an Emscripten toolchain, e.g.:\n\n" +
      "  emcmake cmake -S . -B build-wasm\n" +
      "  cmake --build build-wasm\n\n" +
      "The build copies scap_app.js/.wasm into this web/ directory automatically.";
    return;
  }

  Module = await createScapModule();
  callScapRunJson = Module.cwrap("scap_run_json", "number", ["string", "number", "string"]);
  callScapParseInputJson = Module.cwrap("scap_parse_input_json", "number", ["string", "number"]);
  callScapFree = Module.cwrap("scap_free", null, ["number"]);

  Module.FS.mkdir("/data");

  state.moduleReady = true;
  setStatus("Engine ready. Load a Data folder and an input file.", "ok");
  updateButtons();
}

function callJson(fn, args) {
  const ptr = fn(...args);
  if (!ptr) {
    return null;
  }
  const text = Module.UTF8ToString(ptr);
  callScapFree(ptr);
  try {
    return JSON.parse(text);
  } catch (error) {
    throw new Error(`Malformed JSON from engine: ${error.message}`);
  }
}

// --- Virtual filesystem: mirror the picked Data folder into MEMFS ---------

function ensureDir(path) {
  const parts = path.split("/").filter(Boolean);
  let current = "";
  for (const part of parts) {
    current += `/${part}`;
    try {
      Module.FS.mkdir(current);
    } catch (error) {
      // Already exists; ignore.
    }
  }
}

function virtualDataPath(file) {
  const relative = file.webkitRelativePath || file.name;
  const segments = relative.split("/");
  // Drop the top-level folder name the browser reports (the picked
  // directory itself) so files land directly under /data/...
  const withoutRoot = segments.length > 1 ? segments.slice(1).join("/") : segments[0];
  return `/data/${withoutRoot}`;
}

async function loadDataDirectory(fileList) {
  const files = Array.from(fileList).filter((f) => f.size > 0 || f.name.includes("."));
  ensureDir("/data");
  let loaded = 0;
  for (const file of files) {
    const target = virtualDataPath(file);
    const dir = target.substring(0, target.lastIndexOf("/"));
    ensureDir(dir);
    const buffer = new Uint8Array(await file.arrayBuffer());
    Module.FS.writeFile(target, buffer);
    loaded += 1;
  }
  return loaded;
}

// --- Input handling ---------------------------------------------------

function looksXml(text) {
  const trimmed = text.trimStart();
  return trimmed.startsWith("<?xml") || trimmed.startsWith("<IATA_SCAP_");
}

function summarizeParsedInput(parsed) {
  const lines = [`Interface version: ${parsed.interfaceVersion || "-"}`, `Cases: ${parsed.cases.length}`, ""];
  parsed.cases.forEach((scapCase, index) => {
    lines.push(`Case ${index + 1}: ${scapCase.type} (id ${scapCase.id})`);
    const blocks = Object.keys(scapCase.numericBlocks);
    lines.push(`  Numeric blocks: ${blocks.length ? blocks.join(", ") : "-"}`);
    blocks.slice(0, 10).forEach((block) => {
      const entries = Object.entries(scapCase.numericBlocks[block]).slice(0, 10);
      lines.push(`    ${block}: ${entries.map(([i, v]) => `${i}=${v}`).join(", ")}`);
    });
    const fields = Object.keys(scapCase.stringFields);
    lines.push(`  String fields: ${fields.length ? fields.join(", ") : "-"}`);
    fields.forEach((field) => {
      lines.push(`    ${field} = ${scapCase.stringFields[field]}`);
    });
  });
  if (parsed.diagnostics.length) {
    lines.push("", "Diagnostics:");
    parsed.diagnostics.forEach((d) => lines.push(`  [${d.severity}] ${d.message}`));
  }
  return lines.join("\n");
}

function summarizeRun(run) {
  if (!run.ok) {
    const lines = ["Calculation failed.", ""];
    run.diagnostics.forEach((d) => lines.push(`[${d.severity}] ${d.message}`));
    return lines.join("\n");
  }

  const lines = [`Type: ${run.type}`, ""];
  if (run.diagnostics.length) {
    lines.push("Diagnostics:");
    run.diagnostics.forEach((d) => lines.push(`  [${d.severity}] ${d.message}`));
    lines.push("");
  }

  lines.push("Main results:");
  run.mainResults.forEach((item) => {
    lines.push(`  ${item.label}: ${item.value}`);
  });

  lines.push("", "Sections:");
  Object.entries(run.sections).forEach(([name, section]) => {
    lines.push(`  ${name} (${section.values.length} values):`);
    section.values.slice(0, 20).forEach((value, index) => {
      const unit = section.units[index] ? ` ${section.units[index]}` : "";
      const description = section.descriptions[index] ? ` | ${section.descriptions[index]}` : "";
      lines.push(`    [${index + 1}] = ${value}${unit}${description}`);
    });
    if (section.values.length > 20) {
      lines.push(`    ... ${section.values.length - 20} more`);
    }
  });

  return lines.join("\n");
}

function download(name, content, mime = "text/plain;charset=utf-8") {
  const blob = new Blob([content], { type: mime });
  const url = URL.createObjectURL(blob);
  const anchor = document.createElement("a");
  anchor.href = url;
  anchor.download = name;
  anchor.click();
  URL.revokeObjectURL(url);
}

// --- Event wiring -------------------------------------------------------

elements.dataDirInput.addEventListener("change", async () => {
  if (!state.moduleReady) {
    return;
  }
  const { files } = elements.dataDirInput;
  if (!files || !files.length) {
    return;
  }
  setStatus("Loading Data folder into the engine...", "warn");
  try {
    const count = await loadDataDirectory(files);
    state.dataDirLoaded = true;
    elements.dataDirCount.textContent = `${count} file(s) loaded`;
    setStatus("Data folder loaded.", "ok");
  } catch (error) {
    setStatus("Failed to load Data folder", "error");
    elements.output.textContent = String(error);
  }
});

elements.inputFile.addEventListener("change", async () => {
  const [file] = elements.inputFile.files;
  if (!file) {
    return;
  }
  try {
    const text = await file.text();
    state.inputText = text;
    state.inputName = file.name;
    state.isXml = looksXml(text);
    state.lastRun = null;
    elements.inputName.textContent = file.name;
    elements.inputFormat.textContent = state.isXml ? "XML input" : "Text input";
    if (state.moduleReady) {
      const parsed = callJson(callScapParseInputJson, [text, state.isXml ? 1 : 0]);
      elements.inputCases.textContent = parsed ? String(parsed.cases.length) : "?";
      elements.output.textContent = parsed ? summarizeParsedInput(parsed) : "Failed to parse input.";
    }
    setStatus("Input loaded.", "ok");
    setBadge("Ready to compute", "muted");
  } catch (error) {
    setStatus("Input parse failed", "error");
    elements.output.textContent = String(error);
  } finally {
    updateButtons();
  }
});

elements.runButton.addEventListener("click", () => {
  if (!state.inputText) {
    return;
  }
  try {
    const run = callJson(callScapRunJson, [state.inputText, state.isXml ? 1 : 0, "/data"]);
    state.lastRun = run;
    elements.output.textContent = summarizeRun(run);
    if (run.ok) {
      setBadge("Calculated", "ok");
      setStatus("Calculation completed.", "ok");
    } else {
      setBadge("Failed", "error");
      setStatus("Calculation failed.", "error");
    }
  } catch (error) {
    setBadge("Failed", "error");
    setStatus("Calculation failed.", "error");
    elements.output.textContent = String(error);
  } finally {
    updateButtons();
  }
});

elements.inspectInputButton.addEventListener("click", () => {
  if (!state.inputText) {
    return;
  }
  const parsed = callJson(callScapParseInputJson, [state.inputText, state.isXml ? 1 : 0]);
  elements.output.textContent = parsed ? summarizeParsedInput(parsed) : "Failed to parse input.";
});

elements.exportTextButton.addEventListener("click", () => {
  if (state.lastRun && state.lastRun.ok) {
    download("SCAP-output.OUT", state.lastRun.textOutput);
  }
});

elements.exportXmlButton.addEventListener("click", () => {
  if (state.lastRun && state.lastRun.ok) {
    download("SCAP-output.OUT.xml", state.lastRun.xmlOutput, "application/xml;charset=utf-8");
  }
});

elements.clearButton.addEventListener("click", () => {
  state.inputText = null;
  state.inputName = null;
  state.lastRun = null;
  elements.inputFile.value = "";
  elements.inputName.textContent = "-";
  elements.inputFormat.textContent = "-";
  elements.inputCases.textContent = "-";
  elements.output.textContent = "Load an input file to begin.";
  setBadge("No result", "muted");
  updateButtons();
});

updateButtons();
initModule();
