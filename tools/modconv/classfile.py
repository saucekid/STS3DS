"""Reads Java class files (JVM spec chapter 4): what the mod converter needs of them, with the code decoded to a list."""
import struct

class Ref(tuple):
    """A field or method: (class, name, descriptor)."""

OPS = {}
def _ops():
    names = ("nop aconst_null iconst_m1 iconst_0 iconst_1 iconst_2 iconst_3 iconst_4 iconst_5 lconst_0 lconst_1 fconst_0 fconst_1 fconst_2 dconst_0 dconst_1 bipush sipush ldc ldc_w ldc2_w "
             "iload lload fload dload aload " + " ".join("%sload_%d" % (t, i) for t in "ilfda" for i in range(4)) + " iaload laload faload daload aaload baload caload saload "
             "istore lstore fstore dstore astore " + " ".join("%sstore_%d" % (t, i) for t in "ilfda" for i in range(4)) + " iastore lastore fastore dastore aastore bastore castore sastore "
             "pop pop2 dup dup_x1 dup_x2 dup2 dup2_x1 dup2_x2 swap " + " ".join(t + o for o in ("add", "sub", "mul", "div", "rem", "neg") for t in "ilfd") +
             " ishl lshl ishr lshr iushr lushr iand land ior lor ixor lxor iinc i2l i2f i2d l2i l2f l2d f2i f2l f2d d2i d2l d2f i2b i2c i2s lcmp fcmpl fcmpg dcmpl dcmpg "
             "ifeq ifne iflt ifge ifgt ifle if_icmpeq if_icmpne if_icmplt if_icmpge if_icmpgt if_icmple if_acmpeq if_acmpne goto jsr ret tableswitch lookupswitch ireturn lreturn freturn dreturn areturn return "
             "getstatic putstatic getfield putfield invokevirtual invokespecial invokestatic invokeinterface invokedynamic new newarray anewarray arraylength athrow checkcast instanceof monitorenter monitorexit "
             "wide multianewarray ifnull ifnonnull goto_w jsr_w").split()
    for i, n in enumerate(names): OPS[i] = n
_ops()
assert OPS[0xC9] == "jsr_w" and OPS[0xB6] == "invokevirtual", OPS

class Method:
    def __init__(self, cls, flags, name, desc): self.cls, self.flags, self.name, self.desc = cls, flags, name, desc; self.code = None; self.locals = self.stack = 0; self.catches = []
    static = property(lambda s: bool(s.flags & 8)); abstract = property(lambda s: bool(s.flags & 0x400))

class ClassFile:
    def __init__(self, data):
        self.d = data; self.p = 0
        if self.u4() != 0xCAFEBABE: raise ValueError("not a class file")
        self.u4(); n = self.u2(); cp = self.cp = [None] * n; i = 1
        while i < n:
            t = self.u1()
            if t == 1: k = self.u2(); cp[i] = data[self.p:self.p + k].replace(b"\xc0\x80", b"\0").decode("utf8", "replace"); self.p += k
            elif t in (3, 4, 5, 6): cp[i] = {3: "I", 4: "F", 5: "J", 6: "D"}[t], struct.unpack_from({3: ">i", 4: ">f", 5: ">q", 6: ">d"}[t], data, self.p)[0]; self.p += 4 if t < 5 else 8
            elif t in (7, 8, 16, 19, 20): cp[i] = t, self.u2()
            elif t in (9, 10, 11, 12, 17, 18): cp[i] = t, self.u2(), self.u2()
            elif t == 15: cp[i] = t, self.u1(), self.u2()
            else: raise ValueError("constant kind %d" % t)
            i += 2 if t in (5, 6) else 1
        self.flags = self.u2(); self.name = self.cname(self.u2()); s = self.u2(); self.sup = self.cname(s) if s else None
        self.interfaces = [self.cname(self.u2()) for _ in range(self.u2())]
        self.fields = {}; self.methods = {}; self.annotations = []; self.bootstraps = []
        for _ in range(self.u2()):
            f, nm, ds = self.u2(), cp[self.u2()], cp[self.u2()]; const = None
            for an, a, b in self.attrs():
                if an == "ConstantValue": const = self.const(struct.unpack_from(">H", data, a)[0])
            self.fields[nm] = (f, ds, const)
        for _ in range(self.u2()):
            m = Method(self.name, self.u2(), cp[self.u2()], cp[self.u2()])
            for an, a, b in self.attrs():
                if an == "Code": self.code(m, a)
            self.methods[m.name, m.desc] = m
        for an, a, b in self.attrs():
            if an == "RuntimeVisibleAnnotations": self.annotations = [cp[struct.unpack_from(">H", data, a + 2)[0]]] if struct.unpack_from(">H", data, a)[0] else []
            if an == "BootstrapMethods":
                n, = struct.unpack_from(">H", data, a); a += 2
                for _ in range(n):
                    r, k = struct.unpack_from(">HH", data, a); self.bootstraps.append((r, struct.unpack_from(">%dH" % k, data, a + 4))); a += 4 + 2 * k
    def u1(self): self.p += 1; return self.d[self.p - 1]
    def u2(self): self.p += 2; return struct.unpack_from(">H", self.d, self.p - 2)[0]
    def u4(self): self.p += 4; return struct.unpack_from(">I", self.d, self.p - 4)[0]
    def cname(self, i): return self.cp[self.cp[i][1]]
    def ref(self, i):
        _, c, nt = self.cp[i]; _, n, d = self.cp[nt]; return Ref((self.cname(c), self.cp[n], self.cp[d]))
    def const(self, i):
        c = self.cp[i]
        if c[0] in ("I", "F", "J", "D"): return c
        if c[0] == 8: return "S", self.cp[c[1]]
        if c[0] == 7: return "C", self.cp[c[1]]
        if c[0] == 15: return "H", self.ref(c[2]), c[1]                 # a method handle
        if c[0] == 16: return "T", self.cp[c[1]]
        raise ValueError("constant %r" % (c,))
    def attrs(self):
        for _ in range(self.u2()):
            n = self.cp[self.u2()]; k = self.u4(); yield n, self.p, self.p + k; self.p += k
    def code(self, m, a):
        d = self.d; m.stack, m.locals, n = struct.unpack_from(">HHI", d, a); base = a + 8; p = 0; out = []; at = {}
        s1 = lambda o: struct.unpack_from(">b", d, base + o)[0]; s2 = lambda o: struct.unpack_from(">h", d, base + o)[0]; h = lambda o: struct.unpack_from(">H", d, base + o)[0]; s4 = lambda o: struct.unpack_from(">i", d, base + o)[0]
        while p < n:
            op = OPS[d[base + p]]; at[p] = len(out); q = p + 1; arg = None
            if op == "bipush": arg = s1(q); q += 1
            elif op == "sipush": arg = s2(q); q += 2
            elif op == "ldc": arg = self.const(d[base + q]); q += 1
            elif op in ("ldc_w", "ldc2_w"): arg = self.const(h(q)); q += 2
            elif op in ("iload", "lload", "fload", "dload", "aload", "istore", "lstore", "fstore", "dstore", "astore", "ret", "newarray"): arg = d[base + q]; q += 1
            elif op == "iinc": arg = d[base + q], s1(q + 1); q += 2
            elif op in ("goto_w", "jsr_w"): arg = ("L", p + s4(q)); q += 4; op = op[:-2]
            elif op.startswith("if") or op in ("goto", "jsr"): arg = ("L", p + s2(q)); q += 2
            elif op in ("getstatic", "putstatic", "getfield", "putfield", "invokevirtual", "invokespecial", "invokestatic"): arg = self.ref(h(q)); q += 2
            elif op == "invokeinterface": arg = self.ref(h(q)); q += 4
            elif op == "invokedynamic":
                _, b, nt = self.cp[h(q)]; _, nm, ds = self.cp[nt]; arg = b, self.cp[nm], self.cp[ds]; q += 4
            elif op in ("new", "anewarray", "checkcast", "instanceof"): arg = self.cname(h(q)); q += 2
            elif op == "multianewarray": arg = self.cname(h(q)), d[base + q + 2]; q += 3
            elif op == "tableswitch":
                q = (q + 3) & ~3; df, lo, hi = s4(q), s4(q + 4), s4(q + 8); q += 12; arg = p + df, [(lo + i, p + s4(q + 4 * i)) for i in range(hi - lo + 1)]; q += 4 * (hi - lo + 1)
            elif op == "lookupswitch":
                q = (q + 3) & ~3; df, k = s4(q), s4(q + 4); q += 8; arg = p + df, [(s4(q + 8 * i), p + s4(q + 8 * i + 4)) for i in range(k)]; q += 8 * k
            elif op == "wide":
                op = OPS[d[base + q]]; arg = h(q + 1); q += 3
                if op == "iinc": arg = arg, s2(q); q += 2
            elif op[-2:-1] == "_" and op[-1].isdigit() and ("load" in op or "store" in op): op, arg = op[:-2], int(op[-1])
            out.append([op, arg]); p = q
        at[n] = len(out)
        for o in out:                                           # where a jump goes, as an index into the list
            if o[0].endswith("switch"): o[1] = at[o[1][0]], [(k, at[t]) for k, t in o[1][1]]
            elif isinstance(o[1], tuple) and o[1] and o[1][0] == "L" and isinstance(o[1][1], int): o[1] = at[o[1][1]]
        k, = struct.unpack_from(">H", d, base + n)
        for i in range(k):
            s, e, t, c = struct.unpack_from(">4H", d, base + n + 2 + 8 * i); m.catches.append((at[s], at[e], at[t], self.cname(c) if c else None))
        m.code = out

def params(desc):
    """The parameter descriptors, and the return's."""
    out, i = [], 1
    while desc[i] != ")":
        j = i
        while desc[j] == "[": j += 1
        j = desc.index(";", j) + 1 if desc[j] == "L" else j + 1
        out.append(desc[i:j]); i = j
    return out, desc[i + 1:]
