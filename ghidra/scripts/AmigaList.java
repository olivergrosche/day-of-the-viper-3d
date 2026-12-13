// Plain listing of an address range. args: OUT START END
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import java.io.*;

public class AmigaList extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        PrintWriter out = new PrintWriter(new FileWriter(a[0]));
        Address s = toAddr(Long.parseLong(a[1].replace("0x", ""), 16)), e = toAddr(Long.parseLong(a[2].replace("0x", ""), 16));
        disassemble(s);
        Listing lst = currentProgram.getListing();
        InstructionIterator it = lst.getInstructions(new AddressSet(s, e), true);
        while (it.hasNext()) { Instruction i = it.next(); out.println(i.getAddress() + "  " + i); }
        out.close();
        println("AMIGA list done");
    }
}
