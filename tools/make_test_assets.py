#!/usr/bin/env python3
"""Gera os áudios e LIPs de teste próprios do AudioHead.

Tudo aqui é sintetizado: tons com envelope de sílabas (parecem "fala" para o
ouvido e para o envelope de amplitude), LIP v1 denso, LIP v1 esparso e TOM3
nos layouts documentados em docs/LIP_FORMAT.md, e FUZ v1 com PCM dentro.

Uso: python3 tools/make_test_assets.py <pasta_saida>
A pasta de saída recebe a árvore Data/ (Sound/FX/AudioHeadTest/...).
"""
import math
import os
import struct
import sys

RATE = 22050
FPS = 30
CH_V1 = 60  # 43 fala + 17 modificadores


# ------------------------------------------------------------------ áudio
def syllable_env(t, rate_hz=4.0, start=0.25, end=None):
    if t < start or (end is not None and t > end):
        return 0.0
    x = (t - start) * rate_hz
    return max(0.0, math.sin(math.pi * (x % 1.0))) ** 1.5


def synth_speech(seconds, base_hz=180.0, rate_hz=4.0, seed=1):
    n = int(seconds * RATE)
    out = []
    for i in range(n):
        t = i / RATE
        env = syllable_env(t, rate_hz, 0.25, seconds - 0.25)
        f = base_hz * (1.0 + 0.06 * math.sin(2 * math.pi * 0.7 * t + seed))
        s = 0.0
        for h, a in ((1, 1.0), (2, 0.5), (3, 0.3), (4, 0.15)):
            s += a * math.sin(2 * math.pi * f * h * t)
        out.append(0.35 * env * s / 1.95)
    return out


def synth_beep(seconds, hz):
    n = int(seconds * RATE)
    return [0.4 * math.sin(2 * math.pi * hz * i / RATE) * min(1.0, (n - i) / 800.0, i / 200.0) for i in range(n)]


def wav_bytes(samples, bits=16, channels=1, rate=RATE):
    if bits == 16:
        frames = b"".join(struct.pack("<h", max(-32768, min(32767, int(s * 32767)))) * channels for s in samples)
    else:
        frames = b"".join(struct.pack("<B", max(0, min(255, int(128 + s * 127)))) * channels for s in samples)
    align = channels * bits // 8
    fmt = struct.pack("<HHIIHH", 1, channels, rate, rate * align, align, bits)
    body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt + b"data" + struct.pack("<I", len(frames)) + frames
    if len(frames) & 1:
        body += b"\x00"
    return b"RIFF" + struct.pack("<I", len(body)) + body


# ------------------------------------------------------------------ LIP
def curves_from_audio(seconds, rate_hz=4.0):
    """Quadros (30 fps) com curvas em alguns canais de fala e um piscar nos modificadores 3/4."""
    frames = int(seconds * FPS)
    table = []
    for f in range(frames):
        t = f / FPS
        e = syllable_env(t, rate_hz, 0.25, seconds - 0.25)
        row = [0.0] * CH_V1
        row[0] = round(e, 4)
        row[3] = round(0.6 * e, 4)
        row[8] = round(0.3 * syllable_env(t + 0.1, rate_hz, 0.25, seconds - 0.25), 4)
        blink = 1.0 if (f % 90) in (40, 41, 42) else 0.0
        row[43 + 3] = blink
        row[43 + 4] = blink
        table.append(row)
    return table


def lip_v1_dense(table):
    frames = len(table)
    payload = struct.pack("<BIII", 2, frames, 0, 43)
    payload += b"".join(struct.pack(f"<{CH_V1}f", *row) for row in table)
    return struct.pack("<III", 1, len(payload), 12) + payload


def lip_v1_sparse(table, first_frame=0):
    """LIP v1 formato 13 (LipGenerator): grade expandida comprimida por corridas de zero.

    Grade: u32 quadros, u32 quadro inicial, u32 43, quadros x 60 floats.
    Compressão: byte != 0 literal; 0x00 + u16 N = N bytes zero.
    Prefixo: u32 1, u32 (tamanho expandido + 16), u32 13.
    """
    grid = struct.pack("<III", len(table), first_frame, 43)
    grid += b"".join(struct.pack(f"<{CH_V1}f", *row) for row in table)
    out = bytearray()
    i = 0
    while i < len(grid):
        if grid[i] != 0:
            out.append(grid[i])
            i += 1
            continue
        j = i
        while j < len(grid) and grid[j] == 0 and j - i < 0xFFFF:
            j += 1
        out += b"\x00" + struct.pack("<H", j - i)
        i = j
    return struct.pack("<III", 1, len(grid) + 16, 13) + bytes(out)


def lip_tom3(seconds, rate_hz=4.0):
    frames = int(seconds * FPS)
    rows = []
    for f in range(frames):
        t = f / FPS
        row = [0.0] * 53
        row[2] = round(syllable_env(t, rate_hz, 0.25, seconds - 0.25), 4)
        rows.append(row)
    payload = struct.pack("<III", frames, 0, 53) + b"".join(struct.pack("<53f", *r) for r in rows)
    return b"TOM3" + struct.pack("<II", len(payload), 12) + payload


def fuz(lip, audio):
    return b"FUZE" + struct.pack("<II", 1, len(lip)) + lip + audio


# ------------------------------------------------------------------ saída
def write(root, rel, data):
    path = os.path.join(root, *rel.split("/"))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "samples/Data"
    base = "Sound/FX/AudioHeadTest"
    sp = synth_speech(3.0)
    table = curves_from_audio(3.0)

    write(out, f"{base}/Caption/Fala.wav", wav_bytes(sp))
    write(out, f"{base}/Caption/Fala.toml",
          '# legenda lateral: mesma pasta e mesmo nome do áudio\n'
          'pt = "Área limpa. Ação concluída, coração tranquilo."\n'
          'en = "Area clear. Action complete, steady heart."\n'.encode("utf-8"))
    write(out, f"{base}/LipWav/Fala.wav", wav_bytes(sp))
    write(out, f"{base}/LipWav/Fala.lip", lip_v1_dense(table))
    write(out, f"{base}/LipWav/Fala.toml", 'pt = "Teste de WAV com LIP."\nen = "WAV plus LIP test."\n'.encode("utf-8"))
    write(out, f"{base}/LipSparse/Fala.fuz", fuz(lip_v1_sparse(table), wav_bytes(sp)))
    write(out, f"{base}/Tom3/Fala.fuz", fuz(lip_tom3(3.0), wav_bytes(sp)))
    write(out, f"{base}/Amplitude/Fala.wav", wav_bytes(synth_speech(2.5, 150.0, 3.0, 2)))
    # fala longa para percurso espacial, pausa e recarga
    write(out, f"{base}/Long/Fala.wav", wav_bytes(synth_speech(20.0, 170.0, 3.5, 3)))
    write(out, f"{base}/Long/Fala.toml",
          'pt = "Fala longa de teste: afaste-se, pause e volte."\nen = "Long test line: walk away, pause, come back."\n'.encode("utf-8"))
    # pasta com alternativas (sem recursão: Sub/ não deve ser sorteada)
    for i, hz in enumerate((140.0, 170.0, 200.0, 230.0)):
        write(out, f"{base}/Folder/alt{i + 1}.wav", wav_bytes(synth_speech(1.2, hz, 5.0, i)))
    write(out, f"{base}/Folder/Sub/nao_sortear.wav", wav_bytes(synth_beep(0.5, 1000.0)))
    # slots: Player/<categoria> e SFX0/<nome>
    for i, hz in enumerate((160.0, 190.0)):
        write(out, f"{base}/Slots/Player/Combat/linha{i + 1}.wav", wav_bytes(synth_speech(1.5, hz, 4.5, i)))
    write(out, f"{base}/Slots/Player/Combat/linha1.toml",
          'pt = "Na mira!"\nen = "On target!"\n'.encode("utf-8"))
    write(out, f"{base}/SFX/Beep/beep1.wav", wav_bytes(synth_beep(0.3, 880.0)))
    write(out, f"{base}/SFX/Beep/beep2.wav", wav_bytes(synth_beep(0.3, 660.0)))
    # 8 bits estéreo 11025 Hz (formatos aceitos)
    write(out, f"{base}/Formats/pcm8_stereo_11k.wav",
          wav_bytes([0.3 * math.sin(2 * math.pi * 440 * i / 11025) for i in range(11025)], 8, 2, 11025))
    # mapas de extensão
    write(out, "F4SE/Plugins/AudioHead/Test/StemMap.toml",
          '"Fallout4.esm/151446" = "Starlight Drive-In"\n'
          '"Fallout4.esm/1" = "../fora"\n'
          '"Fallout4.esm/2" = "virus.exe"\n'.encode("utf-8"))
    write(out, "F4SE/Plugins/AudioHead/Test/Discovery.toml",
          '["Fallout4.esm/3988"]\n'
          '"Sanctuary" = [-79000.0, 90000.0, 7800.0, 4000.0]\n'
          '"RedRocket" = [-58000.0, 76000.0, 7000.0, 3000.0]\n'.encode("utf-8"))
    print("ativos de teste gerados em", out)


if __name__ == "__main__":
    main()
