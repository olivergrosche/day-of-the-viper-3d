// Ghidra post-analysis script for Day of the Viper (bin/viper_orig.exe).
// - renames default FUN_ names to f_LLLLL (our linear notation, load segment 0)
// - decompiles every function into <outdir>/viper_decomp.c and lists them in functions.csv
// Arg 0: output directory (labels/prototypes are applied by ViperPre.java)
// @category Viper
import java.io.PrintWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;

import ghidra.app.decompiler.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.symbol.*;

public class ViperPost extends GhidraScript {
	static final long ENTRY_LIN = 0x15168L;
	static final int DGROUP = 0x18D4;

	long baseFlat;
	int baseSeg;
	SegmentedAddressSpace sp;

	Address fix(long flat) {
		Address a = sp.getAddress(flat);
		MemoryBlock b = currentProgram.getMemory().getBlock(a);
		if (b == null) {
			return null;
		}
		int seg = ((SegmentedAddress) b.getStart()).getSegment();
		long off = flat - ((long) seg << 4);
		if (off < 0 || off > 0xFFFF) {
			return a;
		}
		return sp.getAddress(seg, (int) off);
	}

	String ours(Address a) {
		SegmentedAddress s = (SegmentedAddress) a;
		return String.format("0x%05X (%04X:%04X)", a.getOffset() - baseFlat, s.getSegment() - baseSeg,
			s.getSegmentOffset());
	}

	// split "addr,name,comment" where comment may be quoted
	static String[] csv(String line) {
		String[] r = new String[] { "", "", "" };
		int i = 0, f = 0;
		StringBuilder sb = new StringBuilder();
		boolean q = false;
		while (i < line.length() && f < 3) {
			char c = line.charAt(i++);
			if (c == '"') {
				q = !q;
			}
			else if (c == ',' && !q && f < 2) {
				r[f++] = sb.toString().trim();
				sb.setLength(0);
			}
			else {
				sb.append(c);
			}
		}
		r[f] = sb.toString().trim();
		return r;
	}

	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		sp = (SegmentedAddressSpace) currentProgram.getAddressFactory().getDefaultAddressSpace();
		Address entry = currentProgram.getSymbolTable().getExternalEntryPointIterator().next();
		baseFlat = entry.getOffset() - ENTRY_LIN;
		baseSeg = (int) (baseFlat >> 4);

		// 2. our names for unnamed functions
		FunctionManager fm = currentProgram.getFunctionManager();
		for (Function f : fm.getFunctions(true)) {
			if (f.getSymbol().getSource() == SourceType.DEFAULT) {
				f.setName(String.format("f_%05X", f.getEntryPoint().getOffset() - baseFlat),
					SourceType.ANALYSIS);
			}
		}

		// calling conventions from the return instructions (MSC cdecl: caller pops the args).
		// Ghidra's default for unknown functions (__stdcall16near) makes SP drift at every far call.
		java.util.Map<String, Integer> before = new java.util.TreeMap<>(), after = new java.util.TreeMap<>();
		Listing listing = currentProgram.getListing();
		for (Function f : fm.getFunctions(true)) {
			before.merge(f.getCallingConventionName(), 1, Integer::sum);
			if (f.getSignatureSource() != SourceType.USER_DEFINED) {
				boolean far = false, near = false, imm = false;
				for (Instruction ins : listing.getInstructions(f.getBody(), true)) {
					String m = ins.getMnemonicString().toUpperCase();
					if (m.startsWith("RET")) {
						imm |= ins.getNumOperands() > 0;
						far |= m.equals("RETF");
						near |= m.equals("RET");
					}
				}
				String cc = null;
				if (far && !near) {
					cc = imm ? "__stdcall16far" : "__cdecl16far";
				}
				else if (near && !far) {
					cc = imm ? "__stdcall16near" : "__cdecl16near";
				}
				else if (!far && !near) {
					// no RET in the body (ends in a jump): decide by how it is called
					boolean cf = false, cn = false;
					for (Reference r : getReferencesTo(f.getEntryPoint())) {
						Instruction ci = getInstructionAt(r.getFromAddress());
						if (ci == null || !r.getReferenceType().isCall()) {
							continue;
						}
						String m = ci.getMnemonicString().toUpperCase();
						cf |= m.equals("CALLF");
						cn |= m.equals("CALL");
					}
					if (cf && !cn) {
						cc = "__cdecl16far";
					}
					else if (cn && !cf) {
						cc = "__cdecl16near";
					}
					if (cc == null) {
						println("VIPER post: convention unknown: " + f.getName());
					}
				}
				if (cc != null && !cc.equals(f.getCallingConventionName())) {
					f.setCallingConvention(cc);
				}
			}
			after.merge(f.getCallingConventionName(), 1, Integer::sum);
		}
		println("VIPER post: calling conventions before " + before + " after " + after);

		// 3. decompile everything
		Path out = Paths.get(args[0]);
		Files.createDirectories(out);
		DecompInterface di = new DecompInterface();
		di.openProgram(currentProgram);
		int ok = 0, fail = 0;
		try (PrintWriter c = new PrintWriter(out.resolve("viper_decomp.c").toFile(), StandardCharsets.UTF_8);
				PrintWriter l = new PrintWriter(out.resolve("functions.csv").toFile(), StandardCharsets.UTF_8)) {
			c.println("// Day of the Viper - Ghidra decompilation of bin/viper_orig.exe");
			c.println("// Addresses: 0xLLLLL linear (load segment 0) and SSSS:OOOO as in labels.csv");
			c.println("// Ghidra segment = our segment + 0x" + Integer.toHexString(baseSeg) +
				", DS (DGROUP) = 0x" + Integer.toHexString(DGROUP) + " ours");
			l.println("linear,segoff,size,name,decompiled");
			for (Function f : fm.getFunctions(true)) {
				monitor.checkCancelled();
				DecompileResults r = di.decompileFunction(f, 60, monitor);
				boolean done = r.decompileCompleted() && r.getDecompiledFunction() != null;
				String tag = ours(f.getEntryPoint());
				c.println();
				c.println("// ==== " + tag + " " + f.getName() + "  size " + f.getBody().getNumAddresses());
				if (done) {
					c.println(r.getDecompiledFunction().getC());
					ok++;
				}
				else {
					c.println("// decompile failed: " + r.getErrorMessage());
					fail++;
				}
				String[] t = tag.split(" ");
				l.println(t[0] + "," + t[1].replaceAll("[()]", "") + "," + f.getBody().getNumAddresses() +
					"," + f.getName() + "," + (done ? 1 : 0));
			}
		}
		di.dispose();
		println("VIPER post: decompiled " + ok + ", failed " + fail + " -> " + out);
	}
}
