"""devkitARM's 3dsx.ld for the code-only update: the program's own .rodata goes in the writable segment, where its words are
put back at the start; the libraries' stays read-only.   python tools/update_ld.py <3dsx.ld> <update.ld>"""
import sys
s = open(sys.argv[1]).read().replace("\r", ""); a = s.index("\t.rodata :"); z = s.index("\n", s.index("} : rodata", a)) + 1; own = s[a:z]
s = s[:a] + "\t.rolib :\n\t{\n\t\t*lib*.a:*(.rodata .rodata.*)\n\t\t. = ALIGN(4);\n\t} : rodata\n" + s[z:]
d = s.index("\t.data :"); open(sys.argv[2], "w", newline="\n").write(s[:d] + own.replace("} : rodata", "} : data") + "\n" + s[d:])
