#pragma once

// Plain-C boundary over the SCAP engine, shared by the CLI (statically
// linked) and the Emscripten/WebAssembly build (exported functions called
// from JavaScript). Every function returns a heap-allocated, null-terminated
// JSON string that must be released with scap_free(); see CApi.cpp for the
// exact JSON schema of each call.

#ifdef __cplusplus
extern "C" {
#endif

// Parses a SCAP input document (plain-text .IN or IATA XML) without running
// the engine. Useful for "inspect input" style UI features.
//   inputText: raw file contents.
//   isXml: 0 for the text format, non-zero for XML.
char *scap_parse_input_json(const char *inputText, int isXml);

// Parses `inputText`, resolves referenced data files under `dataDirectory`
// and runs the takeoff/landing calculation, returning results, diagnostics
// and both text/XML serializations of the output.
char *scap_run_json(const char *inputText, int isXml, const char *dataDirectory);

// Frees a string previously returned by any scap_*_json function.
void scap_free(char *ptr);

#ifdef __cplusplus
}
#endif
