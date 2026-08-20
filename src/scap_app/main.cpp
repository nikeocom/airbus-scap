// Entry point for the WebAssembly build. All real work happens through the
// exported C API in scap/CApi.h, called directly from JavaScript via
// Module.ccall/cwrap; this executable exists only so Emscripten has a main()
// to link the runtime around.
int main()
{
    return 0;
}
