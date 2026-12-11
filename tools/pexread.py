#!/usr/bin/env python3
"""Leitor independente de PEX do Fallout 4 (3.9, game ID 2), para conferir o .pex
gerado (ou o compilado pelo CK) contra o AudioHead.psc.

Segue a ordem de campos usada por leitores públicos de PEX (Champollion/Caprica),
inclusive debug info, structs, variáveis e propriedades, para também aceitar um
.pex do Creation Kit.

Uso: pexread.py AudioHead.pex [AudioHead.psc]   (sai com 1 se divergir)
"""
import struct
import sys


class R:
    def __init__(self, b):
        self.b, self.p = b, 0

    def take(self, fmt):
        v = struct.unpack_from("<" + fmt, self.b, self.p)
        self.p += struct.calcsize("<" + fmt)
        return v if len(v) > 1 else v[0]

    def wstr(self):
        n = self.take("H")
        s = self.b[self.p:self.p + n].decode("latin-1")
        if len(s) != n:
            raise ValueError("string truncada")
        self.p += n
        return s


def read_value(r):
    t = r.take("B")
    if t == 0:
        return None
    if t in (1, 2):
        return r.take("H")
    if t == 3:
        return r.take("i")
    if t == 4:
        return r.take("f")
    if t == 5:
        return r.take("B")
    raise ValueError(f"tipo de valor {t}")


def read(data):
    r = R(data)
    magic, major, minor, game = r.take("IBBH")
    if magic != 0xFA57C0DE:
        raise ValueError("magic inválido")
    r.take("Q")
    src, user, machine = r.wstr(), r.wstr(), r.wstr()
    strings = [r.wstr() for _ in range(r.take("H"))]
    S = lambda: strings[r.take("H")]
    if r.take("B"):
        r.take("Q")
        for _ in range(r.take("H")):
            S(); S(); S(); r.take("B")
            for _ in range(r.take("H")):
                r.take("H")
        for _ in range(r.take("H")):
            S(); S(); S(); r.take("I")
            for _ in range(r.take("H")):
                S()
        for _ in range(r.take("H")):
            S(); S()
            for _ in range(r.take("H")):
                S()
    uflags = {}
    for _ in range(r.take("H")):
        n = S()
        uflags[n] = r.take("B")
    objects = []
    for _ in range(r.take("H")):
        oname = S()
        size = r.take("I")
        start = r.p
        parent, doc, const, oflags, auto = S(), S(), r.take("B"), r.take("I"), S()
        if r.take("H"):
            raise ValueError("structs não esperados")
        for _ in range(r.take("H")):  # variáveis
            S(); S(); r.take("I"); read_value(r); r.take("B")
        if r.take("H"):
            raise ValueError("propriedades não esperadas")
        funcs = []
        for _ in range(r.take("H")):
            sname = S()
            for _ in range(r.take("H")):
                fname, rtype, fdoc, fuf, ff = S(), S(), S(), r.take("I"), r.take("B")
                params = [(S(), S()) for _ in range(r.take("H"))]
                locs = [(S(), S()) for _ in range(r.take("H"))]
                ninstr = r.take("H")
                funcs.append(dict(state=sname, name=fname, ret=rtype, flags=ff, params=params,
                                  locals=locs, instructions=ninstr))
        if r.p - start + 4 != size and r.p - start != size:
            raise ValueError("tamanho do objeto não confere")
        objects.append(dict(name=oname, parent=parent, const=const, flags=oflags, funcs=funcs))
    if r.p != len(data):
        raise ValueError(f"{len(data) - r.p} bytes sobrando")
    return dict(version=(major, minor), game=game, source=src, userflags=uflags, objects=objects)


def main():
    pex = read(open(sys.argv[1], "rb").read())
    ok = pex["version"] == (3, 9) and pex["game"] == 2 and len(pex["objects"]) == 1
    obj = pex["objects"][0]
    print(f"PEX {pex['version'][0]}.{pex['version'][1]} jogo {pex['game']} objeto {obj['name']} "
          f"flags {obj['flags']:#x} funções {len(obj['funcs'])}")
    hidden_bit = pex["userflags"].get("hidden")
    ok &= hidden_bit is not None and bool(obj["flags"] & (1 << hidden_bit))
    # O compilador do CK pode acrescentar funções automáticas de estado.
    auto = {"getstate", "gotostate", "onbeginstate", "onendstate"}
    obj["funcs"] = [f for f in obj["funcs"] if f["name"].lower() not in auto]
    for f in obj["funcs"]:
        ok &= f["flags"] == 3 and f["instructions"] == 0 and not f["locals"]
    if len(sys.argv) > 2:
        sys.path.insert(0, __import__("os").path.dirname(__file__))
        from pexgen import parse_psc
        name, _, funcs = parse_psc(open(sys.argv[2], encoding="ascii").read())
        # O compilador do CK não preserva a ordem do .psc: compara por nome.
        want = {n: (r.lower(), [(p, t.lower()) for p, t in ps]) for n, r, ps in funcs}
        got = {f["name"]: (f["ret"].lower(), [(p, t.lower()) for p, t in f["params"]]) for f in obj["funcs"]}
        if name != obj["name"] or len(obj["funcs"]) != len(got):
            ok = False
            print("  nome do script ou função duplicada")
        for n in sorted(set(want) | set(got)):
            if want.get(n) != got.get(n):
                ok = False
                print("  diverge:", n, want.get(n), "x", got.get(n))
        if ok:
            print(f"  confere com {sys.argv[2]}: {len(want)} funções, nomes/tipos/parâmetros iguais")
    print("OK" if ok else "FALHOU")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
