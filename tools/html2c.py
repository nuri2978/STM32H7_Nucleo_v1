#!/usr/bin/env python3
"""
web/index.html dosyasını C kaynak dosyasına (Core/Src/web_page.c) çevirir.

Kullanım (depo kök dizininde):
    python3 tools/html2c.py

HTML'i değiştirdikten sonra bu betiği çalıştırıp projeyi yeniden derleyin.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "web", "index.html")
DST = os.path.join(ROOT, "Core", "Src", "web_page.c")


def c_escape_line(data: bytes) -> str:
    out = []
    for b in data:
        if b == 0x5C:            # backslash
            out.append("\\\\")
        elif b == 0x22:          # "
            out.append('\\"')
        elif b == 0x0A:
            out.append("\\n")
        elif b == 0x09:
            out.append("\\t")
        elif b == 0x0D:
            continue
        elif b == 0x3F:          # ? (trigraph'lardan kaçınmak için)
            out.append("\\077")
        elif 0x20 <= b < 0x7F:
            out.append(chr(b))
        else:                    # UTF-8 baytları: 3 haneli oktal (güvenli)
            out.append("\\%03o" % b)
    return "".join(out)


def main() -> int:
    with open(SRC, "rb") as f:
        html = f.read()

    lines = html.split(b"\n")
    body = []
    for i, line in enumerate(lines):
        if i < len(lines) - 1:
            line += b"\n"
        if line:
            body.append('  "%s"' % c_escape_line(line))

    text = (
        "/* Bu dosya tools/html2c.py tarafindan web/index.html'den OTOMATIK uretilir.\n"
        " * Elle duzenlemeyin; web/index.html'i degistirip betigi tekrar calistirin. */\n"
        '#include "web_page.h"\n\n'
        "const char web_index_html[] =\n"
        + "\n".join(body)
        + ";\n\n"
        "const size_t web_index_html_len = sizeof(web_index_html) - 1U;\n"
    )

    with open(DST, "w", encoding="ascii", newline="\n") as f:
        f.write(text)

    print("%s -> %s (%d bayt)" % (os.path.relpath(SRC, ROOT), os.path.relpath(DST, ROOT), len(html)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
