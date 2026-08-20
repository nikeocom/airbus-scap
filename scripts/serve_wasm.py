#!/usr/bin/env python3
import argparse
import functools
import http.server
import mimetypes
import socketserver
from pathlib import Path


class WasmRequestHandler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cross-Origin-Resource-Policy", "cross-origin")
        super().end_headers()


def main():
    parser = argparse.ArgumentParser(description="Serve the Qt WebAssembly SCAP app with the headers required by wasm_multithread.")
    parser.add_argument("directory", nargs="?", default="build-wasm/src/scap_app", help="Directory containing scap_app.html/js/wasm")
    parser.add_argument("--port", type=int, default=8080)
    args = parser.parse_args()

    directory = Path(args.directory).resolve()
    if not directory.exists():
        raise SystemExit(f"Directory does not exist: {directory}")

    mimetypes.add_type("application/wasm", ".wasm")
    handler = functools.partial(WasmRequestHandler, directory=str(directory))
    with socketserver.TCPServer(("127.0.0.1", args.port), handler) as server:
        print(f"Serving {directory}")
        print(f"Open http://127.0.0.1:{args.port}/index.html")
        server.serve_forever()


if __name__ == "__main__":
    main()
