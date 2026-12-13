// For every call to TARGET: the immediate loaded into D0 before it, the calling function and the strings that
// function references. args: OUT TARGET
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.scalar.Scalar;
import java.io.*;
import java.util.*;

public class AmigaCalls extends GhidraScript {
    String str(Address a) {
        try {
            StringBuilder b = new StringBuilder();
            for (int i = 0; i < 48; i++) {
                int c = getByte(a.add(i)) & 0xFF;
                if (c == 0) break;
                if (c < 32 || c > 126) return null;
                b.append((char) c);
            }
            return b.length() >= 4 ? b.toString() : null;
        } catch (Exception e) { return null; }
    }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        PrintWriter out = new PrintWriter(new FileWriter(a[0]));
        Address target = toAddr(Long.parseLong(a[1].replace("0x", ""), 16));
        Listing lst = currentProgram.getListing();
        for (Reference r : getReferencesTo(target)) {
            if (!r.getReferenceType().isCall()) continue;
            Address from = r.getFromAddress();
            Instruction ins = lst.getInstructionAt(from);
            String imm = "?";
            Instruction p = ins;
            for (int k = 0; k < 6 && p != null; k++) {
                p = p.getPrevious();
                if (p == null) break;
                String m = p.getMnemonicString().toLowerCase();
                if ((m.startsWith("moveq") || m.startsWith("move")) && p.getNumOperands() == 2 &&
                    p.getDefaultOperandRepresentation(1).equalsIgnoreCase("D0")) {
                    Scalar s = p.getScalar(0);
                    imm = s != null ? Long.toString(s.getSignedValue()) : p.toString();
                    break;
                }
            }
            Function f = getFunctionContaining(from);
            Set<String> strs = new LinkedHashSet<>();
            if (f != null)
                for (Address ad : f.getBody().getAddresses(true)) {
                    Instruction i2 = lst.getInstructionAt(ad);
                    if (i2 == null) continue;
                    for (Reference rr : i2.getReferencesFrom()) {
                        String s = str(rr.getToAddress());
                        if (s != null) strs.add(s);
                    }
                    for (int op = 0; op < i2.getNumOperands(); op++) {
                        Scalar sc = i2.getScalar(op);
                        if (sc != null && sc.getUnsignedValue() >= 0x21C90 && sc.getUnsignedValue() < 0x2578C) {
                            String s = str(toAddr(sc.getUnsignedValue()));
                            if (s != null) strs.add(s);
                        }
                    }
                }
            out.println(from + " d0=" + imm + " in " + (f != null ? f.getEntryPoint() : "?") + " :: " + String.join(" | ", strs));
        }
        out.close();
        println("AMIGA calls done");
    }
}
