// Decompile every function that calls TARGET; call sites outside a function get one created from the
// nearest preceding LINK A5 (0x4E55) / MOVEM.L ...,-(SP) (0x48E7). args: OUT TARGET
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class AmigaCallers extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        PrintWriter out = new PrintWriter(new FileWriter(a[0]));
        Address target = toAddr(Long.parseLong(a[1].replace("0x", ""), 16));
        FunctionManager fm = currentProgram.getFunctionManager();
        TreeSet<Address> entries = new TreeSet<>();
        for (Reference r : getReferencesTo(target)) {
            if (!r.getReferenceType().isCall()) continue;
            Address from = r.getFromAddress();
            Function f = fm.getFunctionContaining(from);
            if (f == null) {
                Address p = from;
                for (int k = 0; k < 4000; k += 2) {
                    p = from.subtract(k);
                    int w = ((getByte(p) & 0xFF) << 8) | (getByte(p.add(1)) & 0xFF);
                    if (w == 0x4E55 || w == 0x48E7) break;
                }
                disassemble(p);
                f = createFunction(p, null);
                if (f == null) f = fm.getFunctionContaining(from);
            }
            if (f != null) entries.add(f.getEntryPoint());
            else out.println("// no function for call at " + from);
        }
        DecompInterface d = new DecompInterface();
        d.openProgram(currentProgram);
        for (Address e : entries) {
            Function f = fm.getFunctionAt(e);
            DecompileResults r = d.decompileFunction(f, 90, monitor);
            out.println("// ==== " + e + " size " + f.getBody().getNumAddresses());
            out.println(r.decompileCompleted() ? r.getDecompiledFunction().getC() : "// failed: " + r.getErrorMessage());
        }
        out.close();
        println("AMIGA callers done: " + entries.size());
    }
}
