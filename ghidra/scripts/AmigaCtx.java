// For every call to TARGET: the 10 instructions before it (68000 listing). args: OUT TARGET
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class AmigaCtx extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        PrintWriter out = new PrintWriter(new FileWriter(a[0]));
        Address target = toAddr(Long.parseLong(a[1].replace("0x", ""), 16));
        Listing lst = currentProgram.getListing();
        TreeSet<Address> calls = new TreeSet<>();
        for (Reference r : getReferencesTo(target)) if (r.getReferenceType().isCall()) calls.add(r.getFromAddress());
        for (Address c : calls) {
            Function f = getFunctionContaining(c);
            out.println("== call at " + c + " in " + (f != null ? f.getEntryPoint() : "?"));
            Instruction i = lst.getInstructionAt(c);
            List<String> prev = new ArrayList<>();
            Instruction p = i;
            for (int k = 0; k < 10 && p != null; k++) { p = p.getPrevious(); if (p != null) prev.add(0, p.getAddress() + "  " + p); }
            for (String s : prev) out.println("   " + s);
            out.println(" > " + c + "  " + i);
            Instruction n = i.getNext();
            for (int k = 0; k < 3 && n != null; k++) { out.println("   " + n.getAddress() + "  " + n); n = n.getNext(); }
        }
        out.close();
        println("AMIGA ctx done");
    }
}
