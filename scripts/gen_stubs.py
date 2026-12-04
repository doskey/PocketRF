"""One-off helper: print default-returning C bodies for every prototype in a header."""
import re, sys

hdr, include = sys.argv[1], sys.argv[2]
src = open(hdr).read()
src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
src = re.sub(r"//[^\n]*", "", src)
src = re.sub(r"#ifdef __cplusplus.*?#endif", "", src, flags=re.S)
# drop typedef'd function pointer types and struct/enum bodies
src = re.sub(r"typedef[^;]*\([^;]*;", "", src)
src = re.sub(r"\{[^{}]*\}", "", src)
protos = re.findall(r"(^|\n)\s*((?:FURI_WARN_UNUSED\s+|FURI_NORETURN\s+)?[A-Za-z_][\w\s\*]*?\b(\w+)\s*\(([^;{}]*)\)\s*;)", src)
out = [f"#include <{include}>", "#include <furi.h>", ""]
for _, full, name, args in protos:
    head = full[: full.index(name)].strip()
    head = head.replace("FURI_WARN_UNUSED", "").strip()
    if head.startswith("typedef") or head.startswith("extern") or head == "return":
        continue
    noreturn = "FURI_NORETURN" in head
    ret = head.replace("FURI_NORETURN", "").strip()
    args = " ".join(args.split())
    names = []
    if args and args != "void":
        for a in args.split(","):
            a = a.strip()
            m = re.search(r"(\w+)\s*(\[[^\]]*\])?$", a)
            if m and a != "...":
                names.append(m.group(1))
    body = "".join(f"    UNUSED({n});\n" for n in names)
    if noreturn:
        body += '    furi_crash("not supported");\n'
    elif ret == "void":
        pass
    elif "*" in ret:
        body += "    return NULL;\n"
    elif ret == "bool":
        body += "    return false;\n"
    elif ret in ("float", "double"):
        body += "    return 0;\n"
    else:
        body += f"    return ({ret})0;\n"
    out.append(f"{ret} {name}({args}) {{\n{body}}}\n")
print("\n".join(out))
