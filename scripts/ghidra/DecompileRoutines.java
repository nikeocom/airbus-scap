// Decompile named routines to C, one file each.
// Args: <outDir> <name> [<name> ...]
// With no names, decompiles every function whose name ends in the Fortran
// trailing underscore.
//@category SCAP
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

public class DecompileRoutines extends GhidraScript {

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) {
            println("usage: DecompileRoutines <outDir> [name ...]");
            return;
        }
        Path outDir = Paths.get(args[0]);
        Files.createDirectories(outDir);

        Set<String> want = new HashSet<>();
        for (int i = 1; i < args.length; i++) {
            want.add(args[i]);
        }

        List<Function> targets = new ArrayList<>();
        FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
        while (it.hasNext()) {
            Function f = it.next();
            String name = f.getName();
            if (want.isEmpty() ? name.endsWith("_") : want.contains(name)) {
                targets.add(f);
            }
        }
        println("decompiling " + targets.size() + " routine(s)");

        DecompInterface di = new DecompInterface();
        di.setOptions(new DecompileOptions());
        if (!di.openProgram(currentProgram)) {
            println("could not open program: " + di.getLastMessage());
            return;
        }

        int done = 0;
        int failed = 0;
        try {
            for (Function f : targets) {
                if (monitor.isCancelled()) {
                    break;
                }
                DecompileResults res = di.decompileFunction(f, 120, monitor);
                if (res == null || !res.decompileCompleted() || res.getDecompiledFunction() == null) {
                    println("FAILED " + f.getName() + ": "
                            + (res == null ? "no result" : res.getErrorMessage()));
                    failed++;
                    continue;
                }
                String c = res.getDecompiledFunction().getC();
                write(outDir.resolve(f.getName() + ".c"), c);
                done++;
                if (done % 100 == 0) {
                    println("  " + done + " done");
                }
            }
        } finally {
            di.dispose();
        }
        println("wrote " + done + " file(s) to " + outDir + ", " + failed + " failure(s)");
    }

    private void write(Path path, String text) throws IOException {
        Files.write(path, text.getBytes(StandardCharsets.UTF_8));
    }
}
