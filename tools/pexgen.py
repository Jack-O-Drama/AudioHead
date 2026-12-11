#!/usr/bin/env python3
"""Gera AudioHead.pex (Fallout 4, PEX 3.9, game ID 2) a partir de AudioHead.psc.

Serve só para scripts com funções `global native` (é o caso do contrato
AudioHead). Layout usado (little-endian):

  u32 0xFA57C0DE, u8 3, u8 9, u16 2 (Fallout 4), u64 hora da compilação,
  wstr arquivo-fonte, wstr usuário, wstr máquina,
  tabela de strings (u16 n, wstr...), u8 0 (sem debug),
  flags de usuário (u16 n, {u16 nome, u8 bit}),
  objetos (u16 n): u16 nome, u32 tamanho (inclui o próprio campo),
    u16 pai, u16 doc, u8 const, u32 flags, u16 estado-auto,
    u16 structs, u16 variáveis, u16 propriedades,
    u16 estados: u16 nome, u16 funções: u16 nome, u16 retorno, u16 doc,
      u32 flags-usuário, u8 flags (1 global | 2 native), u16 params {u16 nome, u16 tipo},
      u16 locais, u16 instruções.

Hidden = bit 0 (Institute_Papyrus_Flags.flg). Valores padrão de parâmetros não
existem no PEX: os chamadores compilam contra o .psc.

O build.bat recompila com o PapyrusCompiler do Creation Kit quando ele existe;
este gerador é a alternativa reproduzível sem o CK.
"""
import re
import struct
import sys

BUILTIN = {"bool": "bool", "int": "int", "float": "float", "string": "string"}


def parse_psc(text):
    header = re.search(r"^\s*Scriptname\s+(\w+)((?:\s+\w+)*)\s*$", text, re.M | re.I)
    if not header:
        raise SystemExit("Scriptname ausente")
    name = header.group(1)
    flags = [f.lower() for f in header.group(2).split()]
    funcs = []
    pat = re.compile(r"^\s*(?:(\w+)\s+)?Function\s+(\w+)\s*\((.*?)\)\s*(.*?)\s*$", re.I)
    for raw in text.splitlines():
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        m = pat.match(line)
        if not m:
            continue
        ret, fname, params, mods = m.groups()
        mods = mods.lower().split()
        if "global" not in mods or "native" not in mods:
            raise SystemExit(f"{fname}: só funções global native são suportadas")
        plist = []
        if params.strip():
            for p in params.split(","):
                decl = p.split("=", 1)[0].strip().split()
                if len(decl) != 2:
                    raise SystemExit(f"{fname}: parâmetro inválido '{p}'")
                ptype, pname = decl
                plist.append((pname, BUILTIN.get(ptype.lower(), ptype)))
        rtype = "None" if not ret else BUILTIN.get(ret.lower(), ret)
        funcs.append((fname, rtype, plist))
    return name, flags, funcs


class Strings:
    def __init__(self):
        self.items, self.index = [], {}

    def __call__(self, s):
        if s not in self.index:
            self.index[s] = len(self.items)
            self.items.append(s)
        return self.index[s]


def wstr(s):
    b = s.encode("ascii")
    return struct.pack("<H", len(b)) + b


def build(psc_text, source_name, timestamp):
    name, flags, funcs = parse_psc(psc_text)
    st = Strings()
    empty = st("")
    obj_name = st(name)
    hidden = st("hidden") if "hidden" in flags else None
    state_body = b""
    for fname, rtype, params in funcs:
        f = struct.pack("<HHHIB", st(fname), st(rtype), empty, 0, 0x01 | 0x02)
        f += struct.pack("<H", len(params))
        for pname, ptype in params:
            f += struct.pack("<HH", st(pname), st(ptype))
        f += struct.pack("<HH", 0, 0)  # locais, instruções
        state_body += f
    states = struct.pack("<H", 1) + struct.pack("<HH", empty, len(funcs)) + state_body
    obj_flags = (1 << 0) if hidden is not None else 0
    body = struct.pack("<HHBIH", empty, empty, 0, obj_flags, empty)
    body += struct.pack("<HHH", 0, 0, 0)  # structs, variáveis, propriedades
    body += states
    obj = struct.pack("<H", obj_name) + struct.pack("<I", len(body) + 4) + body

    out = struct.pack("<IBBHQ", 0xFA57C0DE, 3, 9, 2, timestamp)
    out += wstr(source_name) + wstr("AudioHead") + wstr("build")
    out += struct.pack("<H", len(st.items)) + b"".join(wstr(s) for s in st.items)
    out += b"\x00"  # sem informação de debug
    if hidden is not None:
        out += struct.pack("<H", 1) + struct.pack("<HB", hidden, 0)
    else:
        out += struct.pack("<H", 0)
    out += struct.pack("<H", 1) + obj
    return out


def main():
    if len(sys.argv) < 3:
        raise SystemExit("uso: pexgen.py AudioHead.psc AudioHead.pex [timestamp]")
    text = open(sys.argv[1], encoding="ascii").read()
    ts = int(sys.argv[3]) if len(sys.argv) > 3 else 1765411200  # fixo: build reproduzível
    data = build(text, "AudioHead.psc", ts)
    with open(sys.argv[2], "wb") as f:
        f.write(data)
    print(f"{sys.argv[2]}: {len(data)} bytes")


if __name__ == "__main__":
    main()
