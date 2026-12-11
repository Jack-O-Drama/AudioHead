#!/usr/bin/env python3
"""Monta os ZIPs para o MO2 (raiz do ZIP = conteúdo de Data).

  dist/AudioHead-<versão>.zip         DLL, PEX, PSC, configuração e catálogo
  dist/AudioHead-Testes-<versão>.zip  áudios/LIPs próprios, mapas, perfil de teste
                                          e AudioHeadTest (PEX só se compilado pelo CK)

Uso:
  python tools/package.py --dll build/Release/AudioHead.dll --pex build/pex/AudioHead.pex
                          [--pdb build/Release/AudioHead.pdb] [--test-pex build/pex/AudioHeadTest.pex]
                          [--out dist] [--tests-only]
Não empacota F4SE, o executável do jogo nem mods de terceiros.
"""
import argparse
import os
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VERSION = "1.1.0"
FIXED_TIME = (2026, 12, 10, 0, 0, 0)  # ZIP reproduzível


def add(z, src, arc):
    info = zipfile.ZipInfo(arc.replace("\\", "/"), FIXED_TIME)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.external_attr = 0o644 << 16
    with open(src, "rb") as f:
        z.writestr(info, f.read())


def add_tree(z, src_root, arc_root):
    for base, _, files in sorted(os.walk(src_root)):
        for name in sorted(files):
            full = os.path.join(base, name)
            rel = os.path.relpath(full, src_root)
            add(z, full, os.path.join(arc_root, rel) if arc_root else rel)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dll")
    ap.add_argument("--pdb")
    ap.add_argument("--pex")
    ap.add_argument("--test-pex")
    ap.add_argument("--out", default=os.path.join(ROOT, "dist"))
    ap.add_argument("--tests-only", action="store_true")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)

    if not a.tests_only:
        if not a.dll or not os.path.isfile(a.dll):
            sys.exit("AudioHead.dll não encontrada: compile com build.bat (MSVC x64) antes de empacotar")
        if not a.pex or not os.path.isfile(a.pex):
            sys.exit("AudioHead.pex não encontrado")
        main_zip = os.path.join(a.out, f"AudioHead-{VERSION}.zip")
        with zipfile.ZipFile(main_zip, "w") as z:
            add(z, a.dll, "F4SE/Plugins/AudioHead.dll")
            if a.pdb and os.path.isfile(a.pdb):
                add(z, a.pdb, "F4SE/Plugins/AudioHead.pdb")
            add(z, os.path.join(ROOT, "config", "AudioHead.toml"), "F4SE/Plugins/AudioHead/AudioHead.toml")
            add(z, os.path.join(ROOT, "config", "HelloCatalog.toml"), "F4SE/Plugins/AudioHead/HelloCatalog.toml")
            add(z, a.pex, "Scripts/AudioHead.pex")
            add(z, os.path.join(ROOT, "papyrus", "AudioHead.psc"), "Scripts/Source/User/AudioHead.psc")
            add(z, os.path.join(ROOT, "docs", "LEIAME_MO2.txt"), "AudioHead - LEIAME.txt")
        print("gerado:", main_zip)

    test_zip = os.path.join(a.out, f"AudioHead-Testes-{VERSION}.zip")
    with zipfile.ZipFile(test_zip, "w") as z:
        add_tree(z, os.path.join(ROOT, "samples", "Data"), "")
        add(z, os.path.join(ROOT, "config", "test", "AudioHead.toml"), "F4SE/Plugins/AudioHead/AudioHead.toml")
        add(z, os.path.join(ROOT, "papyrus", "AudioHeadTest.psc"), "Scripts/Source/User/AudioHeadTest.psc")
        if a.test_pex and os.path.isfile(a.test_pex):
            add(z, a.test_pex, "Scripts/AudioHeadTest.pex")
        add(z, os.path.join(ROOT, "docs", "TESTES_NO_JOGO.md"), "AudioHead - TESTES.md")
    print("gerado:", test_zip)


if __name__ == "__main__":
    main()
