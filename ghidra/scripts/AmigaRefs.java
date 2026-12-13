// All references (any type) to each TARGET, with the 6 instructions before. args: OUT TARGET...
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class AmigaRefs extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        PrintWriter out = new PrintWriter(new FileWriter(a[0]));
        Listing lst = currentProgram.getListing();
        for (int t = 1; t < a.length; t++) {
            Address target = toAddr(Long.parseLong(a[t].replace("0x", ""), 16));
            out.println("##### refs to " + target);
            for (Reference r : getReferencesTo(target)) {
                Address c = r.getFromAddress();
                out.println("== " + r.getReferenceType() + " from " + c);
                Instruction i = lst.getInstructionAt(c);
                if (i == null) continue;
                List<String> prev = new ArrayList<>();
                Instruction p = i;
                for (int k = 0; k < 6 && p != null; k++) { p = p.getPrevious(); if (p != null) prev.add(0, p.getAddress() + "  " + p); }
                for (String s : prev) out.println("   " + s);
                out.println(" > " + c + "  " + i);
            }
        }
        out.close();
        println("AMIGA refs done");
    }
}
