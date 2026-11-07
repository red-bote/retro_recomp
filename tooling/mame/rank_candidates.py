#!/usr/bin/env python3
"""Rank ~/roms sets by MAME-derived knowledge metrics (spec C1-C5, C7)."""
import os, re, sys, collections

MAME = os.path.expanduser(os.environ.get("MAME_SRC", "~/Documents/recomp-retro/mame/mame"))
ROMS = os.path.expanduser(os.environ.get("ROMDIR", "~/roms"))

# name -> source
name2src = {}
src = None
for line in open(os.path.join(MAME, "src/mame/mame.lst"), encoding="utf-8", errors="replace"):
    line = line.strip()
    if line.startswith("@source:"):
        src = line[len("@source:"):]
    elif src and line and not line.startswith(("//", "/*", "*")):
        name2src[line] = src

sets = {f[:-4] for f in os.listdir(ROMS) if f.endswith((".zip", ".7z"))}

macro_re = re.compile(r'^\s*(GAME|GAMEL|CONS|COMP|SYST)\s*\((.*)\)\s*$', re.M)
cpu_re = re.compile(r'\b(Z80|NSC800|I8080A?|I8085A|M6502|M6510|DECO_CPU\w*|M6800|M6802|M6803|M6808|HD6309E?|MC6809E?|M6809E?|KONAMI|M68000|M68008|M68010|M68020|M68EC020|I8086|I8088|V20|V30|TMS9900|TMS9980A|TMS34010|S2650|CP1610|M6805\w*|I8035|I8039|I8048|I8051|I8751|ADSP2105|H6280|Z8000|SH2\w*|R3000\w*)\s*\(\s*config', re.I)
FLAGS_BAD = ("MACHINE_NOT_WORKING", "MACHINE_IMPERFECT", "MACHINE_UNEMULATED_PROTECTION",
             "MACHINE_NO_SOUND", "MACHINE_WRONG_COLORS", "MACHINE_MECHANICAL")

def split_args(s):
    out, depth, cur, q = [], 0, "", False
    for ch in s:
        if ch == '"': q = not q
        if not q and ch == "(": depth += 1
        if not q and ch == ")": depth -= 1
        if ch == "," and depth == 0 and not q:
            out.append(cur.strip()); cur = ""
        else:
            cur += ch
    out.append(cur.strip())
    return out

srcinfo = {}
def info(path):
    if path in srcinfo: return srcinfo[path]
    full = os.path.join(MAME, "src/mame", path)
    text = open(full, encoding="utf-8", errors="replace").read()
    # also include same-dir headers/companion files with same stem prefix
    stem = os.path.splitext(full)[0]
    extra = ""
    for suf in ("_v.cpp", "_m.cpp", "_a.cpp", ".h"):
        p = stem + suf
        if os.path.exists(p):
            extra += open(p, encoding="utf-8", errors="replace").read()
    alltext = text + extra
    # comment lines
    c = 0; inblock = False
    for l in alltext.splitlines():
        s = l.strip()
        if inblock:
            c += 1
            if "*/" in s: inblock = False
            continue
        if s.startswith("//"): c += 1
        elif "/*" in s:
            c += 1
            if "*/" not in s[s.index("/*"):]: inblock = True
    machines = {}
    for m in macro_re.finditer(text):
        a = split_args(m.group(2))
        if m.group(1) in ("GAME", "GAMEL"):
            name, parent, flags = a[1], a[2], a[-1] if m.group(1) == "GAME" else a[-2]
        else:
            name, parent, flags = a[1], a[2], a[-1]
        machines[name] = (parent, flags, a[-2].strip('"') if m.group(1)=="GAME" else a[-2].strip('"'))
    cpus = collections.Counter(x.upper() for x in cpu_re.findall(alltext))
    r = dict(lines=len(alltext.splitlines()), comments=c, machines=machines, cpus=cpus)
    srcinfo[path] = r
    return r

rows = []
seen_parent = set()
for s in sorted(sets):
    path = name2src.get(s)
    if not path: continue
    i = info(path)
    if s not in i["machines"]: continue
    parent, flags, title = i["machines"][s]
    if parent not in ("0", ""):
        continue  # rank parents only
    bad = [f for f in FLAGS_BAD if f in flags]
    clones = sum(1 for n,(p,_,_) in i["machines"].items() if p == s)
    rows.append((s, path, title, ",".join(f"{k}x{v}" for k,v in i["cpus"].most_common(3)),
                 "OK" if not bad else "|".join(b.replace("MACHINE_","") for b in bad),
                 "SAVE" in flags, i["comments"], i["lines"], clones))

rows.sort(key=lambda r: (r[4] == "OK", r[6]), reverse=True)
n = int(sys.argv[1]) if len(sys.argv) > 1 else 60
print(f"{'set':10} {'driver':28} {'cmt':>5} {'lines':>6} {'cl':>3} {'status':12} cpus | title")
for r in rows[:n]:
    print(f"{r[0]:10} {r[1]:28} {r[6]:5} {r[7]:6} {r[8]:3} {r[4][:12]:12} {r[3]} | {r[2][:40]}")
print(len(rows), "parent sets matched")
