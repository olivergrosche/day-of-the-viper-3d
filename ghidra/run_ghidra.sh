#!/bin/sh
# Ghidra headless analysis of bin/viper_orig.exe
#   -> ghidra/proj/viper.gpr   (Ghidra project, can be opened in the GUI)
#   -> ghidra/out/viper_decomp.c, ghidra/out/functions.csv
# Needs Ghidra 12.1.x (runs on Java 21; 12.2+ needs Java 25).
cd "$(dirname "$0")/.." || exit 1
G=${GHIDRA:-$HOME/dev/ghidra/ghidra_12.1.4_PUBLIC}
export JAVA_HOME=${VIPER_JAVA_HOME:-$HOME/dev/jdk21}
py -3 -I tools/codemap.py --funcs > bin/funcs.txt || exit 1
py -3 -I tools/codemap.py --switches > bin/switches.txt || exit 1
rm -rf ghidra/proj && mkdir -p ghidra/proj ghidra/out
w() { cygpath -w "$1"; }
cmd //c "$(w "$G/support/analyzeHeadless.bat")" "$(w ghidra/proj)" viper \
	-import "$(w bin/viper_orig.exe)" \
	-scriptPath "$(w ghidra/scripts)" \
	-preScript ViperPre.java "$(w bin/funcs.txt)" "$(w labels.csv)" "$(w ghidra/signatures.txt)" "$(w bin/switches.txt)" \
	-postScript ViperPost.java "$(w ghidra/out)" \
	2>&1 | tee ghidra/out/headless.log | grep -E "VIPER|ERROR|Exception|REPORT"
