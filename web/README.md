# SCAP Local Web Interface

A static HTML/CSS/JS frontend that runs the real `scap_core` calculation
engine locally in the browser, compiled to WebAssembly with Emscripten. No
backend, no golden-file replay: every result is computed by the same C++
code the CLI (`scap_cli`) and the native test suite use.

## Build the WebAssembly module

From the repository root, configure and build with an Emscripten toolchain:

```sh
source /path/to/emsdk/emsdk_env.sh   # sets up emcc/emcmake
emcmake cmake -S . -B build-wasm
cmake --build build-wasm --target scap_app
```

The build automatically copies `scap_app.js` and `scap_app.wasm` into this
`web/` directory (see `src/scap_app/CMakeLists.txt`).

## Run it

Serve this directory over HTTP (the WASM module can't be loaded from a
`file://` URL):

```sh
python3 -m http.server 8080 -d web
```

Open <http://localhost:8080>.

## Using the page

1. **Data folder** — click "Select the SCAP Data directory" and pick your
   local `Data/` folder (the one containing `.bdc`, `.pre`, `.LIM`, `.cdl`,
   etc.). The files are copied into the WebAssembly module's in-memory
   filesystem; nothing leaves your machine.
2. **Input file** — load a `.IN` (plain text or XML) or `.xml` SCAP input
   file. The page shows a summary of the parsed cases immediately.
3. **Compute** — runs the actual takeoff/landing calculation (data
   resolution, aircraft table interpolation, and the reverse-engineered
   neural precalc banks), and displays the main results, all result
   sections, and any diagnostics.
4. **Export Text / Export XML** — download the computed result in either
   SCAP output format.

If the Data folder isn't loaded, the engine will still run using its
built-in fallback estimates where possible, but most fields will report
"unable to resolve" diagnostics — load the Data folder for exact results.
