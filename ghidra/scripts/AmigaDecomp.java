// Amiga VX2 (flat 68000 image at 0x10000): after auto analysis, create functions at the addresses given
// (or the function containing them) and write their decompilation to OUT.
// args: OUT addr1 addr2 ...
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import java.io.*;

public class AmigaDecomp extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        PrintWriter out = new PrintWriter(new FileWriter(a[0]));
        DecompInterface d = new DecompInterface();
        d.openProgram(currentProgram);
        FunctionManager fm = currentProgram.getFunctionManager();
        for (int i = 1; i < a.length; i++) {
            Address ad = toAddr(Long.parseLong(a[i].replace("0x", ""), 16));
            Function f = fm.getFunctionContaining(ad);
            if (f == null) {
                disassemble(ad);
                f = createFunction(ad, null);
            }
            if (f == null) { out.println("// no function at " + ad); continue; }
            DecompileResults r = d.decompileFunction(f, 60, monitor);
            out.println("// ==== " + f.getEntryPoint() + " " + f.getName() + " (for " + ad + ")");
            out.println(r.decompileCompleted() ? r.getDecompiledFunction().getC() : "// failed: " + r.getErrorMessage());
            // callers
            for (Function c : f.getCallingFunctions(monitor))
                out.println("// called from " + c.getEntryPoint() + " " + c.getName());
        }
        out.close();
        println("AMIGA done");
    }
}
