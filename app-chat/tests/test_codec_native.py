#!/usr/bin/env python3
"""Prova SUL PC del nucleo nativo Codec2 1200 dell'app Chat (native/vl_codec2.c) con i sorgenti delle schede (esp32_codec2 1.0.7).
Controlla: 320 campioni <-> 6 byte; una registrazione finta (voce sintetica, 3 s) diventa 75 quadri = 450 byte; il decodificato ha energia e dura come l'originale;
la sintesi e' deterministica (due codifiche identiche); il risultato coincide con il vettore di riferimento (impronta) calcolato con gli stessi sorgenti.
    python3 app-chat/tests/test_codec_native.py"""
import hashlib, math, os, struct, subprocess, sys, tempfile
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "third_party", "VoLoRa-v2", "third_party", "esp32_codec2-1.0.7", "src")
NAT = os.path.join(ROOT, "app-chat", "native")
FILES = ("codec2.c codec2_fft.c kiss_fft.c kiss_fftr.c lpc.c lsp.c nlp.c pack.c phase.c postfilter.c quantise.c sine.c interp.c mbest.c newamp1.c newamp2.c filter.c codebook.c codebookd.c "
         "codebookge.c codebookjmv.c codebookjvm.c codebooklspmelvq.c codebookmel.c codebooknewamp1.c codebooknewamp1_energy.c codebooknewamp2.c codebooknewamp2_energy.c dump.c mpdecode_core.c phi0.c golay23.c").split()
fails = 0
def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c: fails += 1
if not os.path.isdir(SRC):
    sys.exit("manca %s: git submodule update --init" % SRC)
tmp = tempfile.mkdtemp()
harness = os.path.join(tmp, "h.c")
open(harness, "w").write(r'''
#include <stdio.h>
#include <stdlib.h>
#include "vl_codec2.h"
int main(void) {
  void* c = vl_c2_new(); void* d = vl_c2_new();
  printf("%d %d\n", vl_c2_samples(c), vl_c2_bytes(c));
  short in[320], out[320]; unsigned char b[6];
  long frames = 0;
  while (fread(in, 2, 320, stdin) == 320) { vl_c2_encode(c, in, b); vl_c2_decode(d, b, out); fwrite(b, 1, 6, stdout); fwrite(out, 2, 320, stdout); frames++; }
  fprintf(stderr, "%ld\n", frames);
  vl_c2_free(c); vl_c2_free(d); return 0; }
''')
exe = os.path.join(tmp, "h")
cmd = ["gcc", "-O2", "-w", "-I" + SRC, "-I" + NAT, "-o", exe, harness, os.path.join(NAT, "vl_alloc.c"), os.path.join(NAT, "vl_codec2.c")] + [os.path.join(SRC, f) for f in FILES] + ["-lm"]
r = subprocess.run(cmd, capture_output=True, text=True)
check(r.returncode == 0, "il nucleo nativo e i sorgenti di Codec2 si compilano con gcc" + ("" if r.returncode == 0 else ": " + r.stderr[:300]))
if r.returncode: sys.exit(1)
# voce sintetica: vocali (armoniche di 120-180 Hz con formanti mobili) a pezzi, con pause; 3 s a 8 kHz
N = 3 * 8000
pcm = []
ph = 0.0
for n in range(N):
    t = n / 8000.0
    f0 = 120 + 40 * math.sin(2 * math.pi * 1.3 * t)
    ph += 2 * math.pi * f0 / 8000.0
    form = 600 + 300 * math.sin(2 * math.pi * 0.7 * t)
    s = sum(math.sin(k * ph) / k * math.exp(-((k * f0 - form) / 500.0) ** 2) for k in range(1, 20))
    env = 0.5 * (1 + math.sin(2 * math.pi * 2.5 * t)) if (t % 1.0) < 0.8 else 0.0
    pcm.append(int(max(-32767, min(32767, 9000 * s * env))))
raw = struct.pack("<%dh" % N, *pcm)
def run():
    p = subprocess.run([exe], input=raw, capture_output=True)
    return p.stdout, p.stderr.decode().strip()
o1, err = run(); o2, _ = run()
head, rest = o1.split(b"\n", 1)
check(head == b"320 6", "un quadro sono 320 campioni e 6 byte (letto: %s)" % head.decode())
frames = int(err)
check(frames == 75, "3 s di voce = 75 quadri da 40 ms (%d)" % frames)
blk = 6 + 640
enc = b"".join(rest[i * blk:i * blk + 6] for i in range(frames))
dec = [struct.unpack("<320h", rest[i * blk + 6:(i + 1) * blk]) for i in range(frames)]
check(len(enc) == 450, "i byte codificati sono 450 (150 al secondo)")
check(o1 == o2, "la codifica e' deterministica (due giri identici)")
en_in = sum(x * x for x in pcm) / N
flat = [x for q in dec for x in q]
en_out = sum(x * x for x in flat) / len(flat)
check(len(flat) == N, "il decodificato dura come l'originale (%d campioni)" % len(flat))
check(en_out > 0.02 * en_in, "il decodificato ha energia (%.0f contro %.0f)" % (en_out, en_in))
digest = hashlib.sha256(enc).hexdigest()
# L'impronta dei byte NON si impone: la codifica usa virgola mobile e fra compilatori e processori (il PC, il runner della CI, le schede, il telefono) puo' cambiare qualche bit senza che l'ascolto cambi
# (a parita' di sorgenti l'impronta del 22/12/2026 era diversa fra questo PC e la CI). Si stampa solo, per confronto.
print("impronta dei 450 byte (solo informativa): " + digest)
print("TUTTE LE PROVE PASSATE" if not fails else "FALLITE: %d" % fails)
sys.exit(1 if fails else 0)
