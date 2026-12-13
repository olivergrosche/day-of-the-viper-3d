// Ghidra pre-analysis script for Day of the Viper (bin/viper_orig.exe).
// Runs after import, before auto-analysis. Changes only the Ghidra database, never the file.
// - DS = DGROUP (0x18D4 + load segment) for all memory blocks
// - "mov ax,N / call far _chkstk" -> "sub sp,N / nop*4" (same stack effect; Ghidra cannot model
//   _chkstk's SP -= AX, which otherwise breaks every stack frame of the MSC code)
// - functions at the entries of our own code map (tools/codemap.py --funcs)
// - labels from labels.csv, prototypes from ghidra/signatures.txt
// Args: funcs.txt labels.csv signatures.txt switches.txt
// @category Viper
import java.math.BigInteger;
import java.nio.file.*;

import ghidra.app.cmd.function.ApplyFunctionSignatureCmd;
import ghidra.app.script.GhidraScript;
import ghidra.app.services.DataTypeManagerService;
import ghidra.app.util.cparser.C.CParserUtils;
import ghidra.program.model.address.*;
import ghidra.program.model.data.FunctionDefinitionDataType;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.*;
import ghidra.program.model.symbol.SourceType;

public class ViperPre extends GhidraScript {
	static final long ENTRY_LIN = 0x15168L; // 1515:0018 in our notation
	static final long CHKSTK_LIN = 0x153BAL; // 1515:026A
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

	static String[] csv(String line) {
		String[] r = new String[] { "", "", "" };
		int i = 0, f = 0;
		StringBuilder sb = new StringBuilder();
		boolean q = false;
		while (i < line.length()) {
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

	void patchChkstk() throws Exception {
		Memory mem = currentProgram.getMemory();
		int cs = 0x1515 + baseSeg; // runtime segment as relocated by the loader
		int off = (int) (CHKSTK_LIN - 0x15150L); // 0x026A
		byte[] call = { (byte) 0x9A, (byte) off, (byte) (off >> 8), (byte) cs, (byte) (cs >> 8) };
		int patched = 0, skipped = 0;
		for (MemoryBlock b : mem.getBlocks()) {
			if (!b.isInitialized()) {
				continue;
			}
			byte[] d = new byte[(int) b.getSize()];
			b.getBytes(b.getStart(), d);
			for (int i = 2; i + 5 <= d.length; i++) {
				boolean m = true;
				for (int k = 0; k < 5 && m; k++) {
					m = d[i + k] == call[k];
				}
				if (!m) {
					continue;
				}
				if (d[i - 2] == (byte) 0x33 && d[i - 1] == (byte) 0xC0) { // "xor ax,ax": no locals
					Address a = b.getStart().add(i - 2);
					clearListing(a, a.add(6));
					mem.setBytes(a, new byte[] { (byte) 0x90, (byte) 0x90, (byte) 0x90, (byte) 0x90,
						(byte) 0x90, (byte) 0x90, (byte) 0x90 });
					patched++;
					continue;
				}
				if (i < 3 || d[i - 3] != (byte) 0xB8) { // not "mov ax, imm16" right before
					println("VIPER pre: _chkstk call not patched at " + b.getStart().add(i));
					skipped++;
					continue;
				}
				byte[] p = { (byte) 0x81, (byte) 0xEC, d[i - 2], d[i - 1], (byte) 0x90, (byte) 0x90,
					(byte) 0x90, (byte) 0x90 };
				Address a = b.getStart().add(i - 3);
				clearListing(a, a.add(7));
				mem.setBytes(a, p);
				patched++;
			}
		}
		println("VIPER pre: _chkstk calls patched " + patched + ", skipped " + skipped);
	}

	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		sp = (SegmentedAddressSpace) currentProgram.getAddressFactory().getDefaultAddressSpace();
		Address entry = currentProgram.getSymbolTable().getExternalEntryPointIterator().next();
		baseFlat = entry.getOffset() - ENTRY_LIN;
		baseSeg = (int) (baseFlat >> 4);
		println("VIPER entry " + entry + " baseSeg=0x" + Integer.toHexString(baseSeg));

		Register ds = currentProgram.getRegister("DS");
		ProgramContext ctx = currentProgram.getProgramContext();
		BigInteger dsVal = BigInteger.valueOf(DGROUP + baseSeg);
		for (MemoryBlock b : currentProgram.getMemory().getBlocks()) {
			if (b.isInitialized()) {
				ctx.setValue(ds, b.getStart(), b.getEnd(), dsVal);
			}
		}

		patchChkstk();


		int made = 0, bad = 0;
		for (String line : Files.readAllLines(Paths.get(args[0]))) {
			line = line.trim();
			if (!line.startsWith("0x")) {
				continue;
			}
			Address a = fix(Long.decode(line.split("\\s+")[0]) + baseFlat);
			if (a == null) {
				bad++;
				continue;
			}
			if (getFunctionAt(a) == null) {
				disassemble(a);
				if (createFunction(a, null) != null) {
					made++;
				}
				else {
					bad++;
				}
			}
		}
		println("VIPER pre: functions created " + made + ", failed " + bad);

		// jump tables from our code map (tools/codemap.py --switches): Ghidra cannot recover
		// "cmp ax,N / jbe / jmp default / add ax,ax / xchg ax,bx / jmp cs:[bx+tbl]"
		int nsw = 0;
		if (args.length > 3) {
			for (String line : Files.readAllLines(Paths.get(args[3]))) {
				String[] p = line.trim().split("\\s+");
				if (p.length < 4) {
					continue;
				}
				Address j = fix(Long.decode(p[0]) + baseFlat);
				if (j == null) {
					continue;
				}
				int cs = ((SegmentedAddress) j).getSegment();
				java.util.ArrayList<Address> dest = new java.util.ArrayList<>();
				for (int k = 3; k < p.length; k++) {
					long flat = Long.decode(p[k]) + baseFlat;
					dest.add(sp.getAddress(cs, (int) (flat - ((long) cs << 4))));
				}
				disassemble(j);
				Instruction ji = getInstructionAt(j);
				if (ji == null) {
					println("VIPER pre: no instruction at switch " + j);
					continue;
				}
				for (Address t : dest) {
					ji.addOperandReference(0, t, ghidra.program.model.symbol.RefType.COMPUTED_JUMP,
						SourceType.USER_DEFINED);
					disassemble(t);
				}
				Function f = getFunctionContaining(j);
				if (f != null) {
					ghidra.app.cmd.function.CreateFunctionCmd.fixupFunctionBody(currentProgram, f, monitor);
					new ghidra.program.model.pcode.JumpTable(j, dest, true,
						ghidra.program.model.pcode.EquateSymbol.FORMAT_DEFAULT).writeOverride(f);
				}
				nsw++;
			}
		}
		println("VIPER pre: jump tables " + nsw);

		int nl = 0;
		for (String line : Files.readAllLines(Paths.get(args[1]))) {
			if (line.isBlank() || line.startsWith("addr,")) {
				continue;
			}
			String[] p = csv(line);
			Address a = p[0].startsWith("DS:")
					? sp.getAddress(DGROUP + baseSeg, Integer.decode(p[0].substring(3)))
					: fix(Long.decode(p[0]) + baseFlat);
			if (a == null || p[1].isEmpty()) {
				continue;
			}
			Function f = getFunctionAt(a);
			if (f != null) {
				f.setName(p[1], SourceType.USER_DEFINED);
			}
			else {
				createLabel(a, p[1], true, SourceType.USER_DEFINED);
			}
			if (!p[2].isEmpty()) {
				setPlateComment(a, p[2]);
			}
			nl++;
		}
		println("VIPER pre: labels applied " + nl);

		int ns = 0;
		for (String line : Files.readAllLines(Paths.get(args[2]))) {
			line = line.trim();
			if (line.isEmpty() || line.startsWith("#")) {
				continue;
			}
			String[] p = line.split("\\|");
			Function f = getGlobalFunctions(p[0]).stream().findFirst().orElse(null);
			if (f == null) {
				println("VIPER pre: no function named " + p[0]);
				continue;
			}
			FunctionDefinitionDataType sig =
				CParserUtils.parseSignature((DataTypeManagerService) null, currentProgram, p[1], false);
			if (sig == null) {
				println("VIPER pre: cannot parse " + p[1]);
				continue;
			}
			new ApplyFunctionSignatureCmd(f.getEntryPoint(), sig, SourceType.USER_DEFINED)
					.applyTo(currentProgram);
			f.setCallingConvention(p.length > 2 ? p[2] : "__cdecl16far");
			ns++;
		}
		println("VIPER pre: signatures applied " + ns);
	}
}
