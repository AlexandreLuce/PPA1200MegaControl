"""
Script PlatformIO (pre) : compresse web/*.html en gzip et génère
src/web_assets.h (tableaux PROGMEM), servis tels quels par l'ESP32
avec "Content-Encoding: gzip".

web/index.html  -> INDEX_HTML_GZ / INDEX_HTML_GZ_LEN
web/update.html -> UPDATE_HTML_GZ / UPDATE_HTML_GZ_LEN

Le fichier n'est réécrit que si son contenu change (pas de
recompilation inutile).
"""
import gzip
import os
import re

try:
    Import("env")  # noqa: F821  (fourni par PlatformIO)
    PROJECT_DIR = env["PROJECT_DIR"]  # noqa: F821
except NameError:  # exécution directe : python scripts/embed_web.py
    PROJECT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

WEB_DIR = os.path.join(PROJECT_DIR, "web")
OUT = os.path.join(PROJECT_DIR, "src", "web_assets.h")


def symbol(filename):
    base = os.path.splitext(filename)[0]
    return re.sub(r"[^A-Za-z0-9]", "_", base).upper() + "_HTML_GZ"


def main():
    parts = [
        "// Fichier généré par scripts/embed_web.py : ne pas modifier.\n",
        "// Source : web/*.html\n",
        "#pragma once\n#include <Arduino.h>\n\n",
    ]
    for name in sorted(os.listdir(WEB_DIR)):
        if not name.endswith(".html"):
            continue
        with open(os.path.join(WEB_DIR, name), "rb") as f:
            raw = f.read()
        data = gzip.compress(raw, compresslevel=9, mtime=0)
        sym = symbol(name)
        lines = []
        for i in range(0, len(data), 20):
            lines.append("  " + ",".join("0x%02x" % b for b in data[i:i + 20]))
        parts.append("// %s : %d octets -> %d octets gzip\n" % (name, len(raw), len(data)))
        parts.append("const uint8_t %s[] PROGMEM = {\n%s\n};\n" % (sym, ",\n".join(lines)))
        parts.append("const size_t %s_LEN = sizeof(%s);\n\n" % (sym, sym))
        print("embed_web: %s %d -> %d octets" % (name, len(raw), len(data)))

    content = "".join(parts)
    old = None
    if os.path.exists(OUT):
        with open(OUT, "r", encoding="utf-8") as f:
            old = f.read()
    if content != old:
        with open(OUT, "w", encoding="utf-8", newline="\n") as f:
            f.write(content)


main()
