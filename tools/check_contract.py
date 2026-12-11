#!/usr/bin/env python3
"""Confere o contrato Papyrus: AudioHead.psc x registro em src/f4se/papyrus_api.cpp.

Para cada função do .psc verifica, no C++:
  - se há um NativeFunctionN com o mesmo nome e N = número de parâmetros;
  - se o tipo de retorno e os tipos dos parâmetros batem (bool/int/float/string/Actor);
  - se o nome consta na lista usada para SetFunctionFlags.
Sai com 1 em qualquer divergência.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from pexgen import parse_psc  # noqa: E402

CPP_TYPE = {"bool": "bool", "int": "SInt32", "float": "float", "string": "BSFixedString", "actor": "Actor*",
            "none": "void"}


def main():
    psc = open(os.path.join(ROOT, "papyrus", "AudioHead.psc"), encoding="ascii").read()
    cpp = open(os.path.join(ROOT, "src", "f4se", "papyrus_api.cpp"), encoding="utf-8").read()
    _, _, funcs = parse_psc(psc)
    flat = re.sub(r"\s+", " ", cpp)
    regs = {}
    for m in re.finditer(r"new NativeFunction(\d+)\s*<\s*StaticFunctionTag\s*,(.*?)>\s*\(\s*\"(\w+)\"", flat):
        n, types, name = int(m.group(1)), [t.strip() for t in m.group(2).split(",")], m.group(3)
        regs[name] = (n, types)
    names_block = re.search(r"kNames\[\]\s*=\s*\{(.*?)\};", flat).group(1)
    flagged = set(re.findall(r"\"(\w+)\"", names_block))
    ok = True
    for fname, rtype, params in funcs:
        want = [CPP_TYPE[rtype.lower()]] + [CPP_TYPE[t.lower()] for _, t in params]
        if fname not in regs:
            print(f"FALTA registro: {fname}")
            ok = False
            continue
        n, got = regs[fname]
        if n != len(params) or got != want:
            print(f"DIVERGE {fname}: psc {want} (N={len(params)}) x cpp {got} (N={n})")
            ok = False
        if fname not in flagged:
            print(f"FALTA em kNames: {fname}")
            ok = False
    extra = set(regs) - {f[0] for f in funcs}
    if extra:
        print("registradas mas ausentes no .psc:", sorted(extra))
        ok = False
    print(f"{len(funcs)} funções no .psc, {len(regs)} registradas: {'OK' if ok else 'FALHOU'}")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
