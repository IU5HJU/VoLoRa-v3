"""Prove del ponte della voce v2 <-> V3 nel reflector (tools/voce_ponte.py, tools/reflector_v3.py): python3 -I tests/sim/test_voce_ponte.py
Tutto sul PC, con client finti e rete finta; i pacchetti v2 sono quelli del protocollo v2 (docs/protocollo.md della v2). Niente schede."""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import nodelink as nl  # noqa: E402
import reflector_v3 as rv  # noqa: E402
import voce_ponte as vp  # noqa: E402
import voce_standard as vs  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


def audio(i):
    return bytes((i * 7 + k) & 255 for k in range(192))


def v2_turn(session, call, pos7, n, parity_every=4, last_audio=None):
    """Un turno v2 come lo trasmette una scheda: START (nominativo e posizione, senza audio), pacchetti di audio, parita' ogni 4, END sull'ultimo."""
    out = [vp.enc_v2_voice(session, 0, vp.FLAG_START | vp.FLAG_CALLSIGN | vp.FLAG_POSITION, call=call, pos=pos7)]
    for i in range(n):
        last = i == n - 1
        out.append(vp.enc_v2_voice(session, i + 1, vp.FLAG_END if last else 0, audio(i) if not last or last_audio is None else last_audio))
        if (i + 1) % parity_every == 0 and not last:
            out.append(vp.enc_v2_voice(session, i + 1, vp.FLAG_PARITY, audio(99)))
    return out


def v3_turn(call, pos, n, last_len=192):
    out = []
    for i in range(n):
        last = i == n - 1
        a = audio(i)[:last_len] if last else audio(i)
        out.append(vs.enc(i, a, call, pos, last=last))
    return out


# ---------------------------------------------------------------- 1. traduzione v2 -> V3
pos7 = vp.pos_v3_to_v2({"lat": 43.7, "lon": 11.25})
t = vp.V2ToV3()
frames = []
for p in v2_turn(0x1234, "IK5PWR", pos7, 9):
    frames += t.feed(p)
d = [vs.dec(f) for f in frames]
check(len(frames) == 10 and all(x is not None for x in d), "v2 -> V3: lo START senza audio diventa uno START V3 senza audio (22 byte), la parita' non fa frame: 1 + 9 frame")
check(len(frames[0]) == 22 and d[0]["payload"] == b"", "il pacchetto 0 e' lo START piccolo, senza audio (come nella v2)")
check([x["seq"] for x in d] == list(range(10)) and [i for i, x in enumerate(d) if x["start"]] == [0, 1, 9] and d[-1]["last"] and not any(x["last"] for x in d[:-1]), "sequenza 0..9, START nei pacchetti 0, 1 (il primo di audio) e nell'ultimo (il nominativo anche nel END, come la v2), ultimo solo nell'ultimo")
check(d[0]["call"] == "IK5PWR" and abs(d[0]["pos"]["lat"] - 43.7) < 1e-4 and abs(d[0]["pos"]["lon"] - 11.25) < 1e-4, "nominativo e posizione del nodo v2 nel primo frame V3")
check(all(x["payload"] == audio(i - 1) for i, x in enumerate(d) if i > 0) and all(x["relayed"] for x in d) and all(x["mode"] == 0 for x in d), "l'audio e' identico byte per byte (nessuna ricodifica), RELAYED acceso, modo 0 (3200 a R5)")
t = vp.V2ToV3()
fr = []
for p in v2_turn(7, "IZ5ABC", pos7, 25):
    fr += t.feed(p)
dd = [vs.dec(f) for f in fr]
check([i for i, x in enumerate(dd) if x["start"]] == [0, 1, 10, 20, 25] and dd[10]["call"] == "IZ5ABC" and dd[25]["call"] == "IZ5ABC", "START nel pacchetto 0, nel 1, ogni 10 (come la voce standard) e nell'ultimo, con il nominativo")
# nodo v2 senza posizione (posizione spenta di base nella v2)
t = vp.V2ToV3()
fr = t.feed(vp.enc_v2_voice(5, 0, vp.FLAG_START | vp.FLAG_CALLSIGN, call="IW5XYZ")) + t.feed(vp.enc_v2_voice(5, 1, vp.FLAG_END, audio(0)))
x = vs.dec(fr[0]) if fr else None
check(len(fr) == 2 and x and x["start"] and x["call"] == "IW5XYZ" and x["pos"] == vp.NO_POSITION and vs.dec(fr[1])["last"], "senza posizione: il nominativo passa e la posizione e' il segnaposto AA00aa, non un luogo inventato")
# fine senza audio (END con 0 frame) e turno senza START
t = vp.V2ToV3()
fr = t.feed(vp.enc_v2_voice(9, 0, vp.FLAG_START | vp.FLAG_CALLSIGN | vp.FLAG_POSITION, call="IK5PWR", pos=pos7)) + t.feed(vp.enc_v2_voice(9, 1, 0, audio(1))) + t.feed(vp.enc_v2_voice(9, 2, vp.FLAG_END))
dd = [vs.dec(f) for f in fr]
check(len(fr) == 3 and dd[2]["last"] and dd[2]["payload"] == b"" and dd[2]["call"] == "IK5PWR", "END senza audio: ultimo frame V3 vuoto, con il nominativo")
t = vp.V2ToV3()
fr = t.feed(vp.enc_v2_voice(12, 1, 0, audio(1))) + t.feed(vp.enc_v2_voice(12, 2, vp.FLAG_CALLSIGN, audio(2), call="IK5PWR")) + t.feed(vp.enc_v2_voice(12, 3, vp.FLAG_END, audio(3)))
dd = [vs.dec(f) for f in fr]
check(len(fr) == 3 and not dd[0]["start"] and dd[1]["start"] and dd[1]["call"] == "IK5PWR" and dd[2]["start"] and dd[2]["last"], "START della v2 perso: il nominativo arriva dal primo pacchetto v2 che lo porta (e dal END)")
t = vp.V2ToV3()
fr = t.feed(vp.enc_v2_voice(11, 40, 0, audio(2)))
x = vs.dec(fr[0])
check(len(fr) == 1 and x and not x["start"], "entrare a meta' turno (nessuno START): l'audio passa, senza nominativo")
check(vp.V2ToV3().feed(b"\x24\x00") == [] and vp.V2ToV3().feed(vp.enc_v2_voice(1, 1, 0, b"x" * 15)) == [], "pacchetto troncato o con audio non multiplo di 16 byte: scartato")

rx = vs.TurnRx()
ev = []
tt = 0.0
t = vp.V2ToV3()
for p in v2_turn(0x2222, "IK5PWR", pos7, 10):
    for f in t.feed(p):
        ev += rx.feed(f, tt); tt += 0.48
check(("turno", "IK5PWR") in ev and sum(1 for e in ev if e[0] == "audio") == 11 and not [e for e in ev if e[0] == "doppio"], "il ricevitore della voce standard V3 (TurnRx) segue il turno tradotto: nominativo, START piccolo e 10 pacchetti di audio")

# ---------------------------------------------------------------- 2. traduzione V3 -> v2
t = vp.V3ToV2(random.Random(3))
pk = []
for f in v3_turn("IU5HJU", {"loc": "JN53ab"}, 25, last_len=100):
    pk += t.feed(f)
pp = [vp.parse_v2_voice(p) for p in pk]
check(all(x is not None for x in pp) and len(pk) == 26, "V3 -> v2: un pacchetto START e uno per frame (25), tutti validi per il controllo v2")
check(pp[0]["flags"] & vp.FLAG_START and pp[0]["call"] == "IU5HJU" and pp[0]["audio"] == b"" and pp[0]["seq"] == 0, "primo pacchetto: START con nominativo, senza audio")
check(all(x["session"] == pp[0]["session"] for x in pp) and [x["seq"] for x in pp] == list(range(26)), "una sessione per turno, seq crescente (resta sotto 128)")
check(all(x["audio"] == audio(i)[:192] for i, x in enumerate(pp[1:25])) and pp[-1]["flags"] & vp.FLAG_END and not any(x["flags"] & vp.FLAG_END for x in pp[:-1]), "audio identico, END sull'ultimo")
check(len(pp[-1]["audio"]) == 96 and all(x["flags"] & vp.FLAG_NOFEC for x in pp) and not any(x["flags"] & vp.FLAG_PARITY for x in pp), "ultimo frame accorciato a un multiplo di 16 byte; flag NOFEC: nessuna parita' attesa")
lat, lon = vp.locator_center("JN53ab")
back = vp.pos_v2_to_v3(pp[0]["pos"])
check(abs(back["lat"] - lat) < 1e-4 and abs(back["lon"] - lon) < 1e-4, "il locatore diventa il suo centro (lat/lon) per la v2")
# copie doppie e frame con RELAYED
t = vp.V3ToV2(random.Random(3))
fs = v3_turn("IU5HJU", {"loc": "JN53ab"}, 4)
n1 = sum(len(t.feed(f)) for f in fs[:3])
n2 = sum(len(t.feed(f)) for f in fs[1:3])
check(n1 == 4 and n2 == 0, "una copia doppia dello stesso frame non produce pacchetti")
check(vp.V3ToV2(random.Random(1)).feed(vs.relay_copy(fs[0])) == [], "un frame V3 gia' RELAYED non si traduce")
# andata e ritorno: v2 -> V3 -> v2
a, b = vp.V2ToV3(), vp.V3ToV2(random.Random(5))
src = v2_turn(0x4321, "IK5PWR", pos7, 12)
fr = [f for p in src for f in a.feed(p)]
# il ritorno vuole frame non RELAYED: li ripulisco come farebbe la copia di un nodo che trasmette in aria
clean = []
for f in fr:
    g = bytearray(f); g[2] &= ~vs.RELAYED_BIT & 0xFF; clean.append(bytes(g))
rt = [p for f in clean for p in b.feed(f)]
pa = [vp.parse_v2_voice(p) for p in src if not vp.parse_v2_voice(p)["flags"] & vp.FLAG_PARITY and vp.parse_v2_voice(p)["audio"]]
pb = [vp.parse_v2_voice(p) for p in rt if vp.parse_v2_voice(p)["audio"]]
check([x["audio"] for x in pa] == [x["audio"] for x in pb] and pb[-1]["flags"] & vp.FLAG_END, "andata e ritorno: l'audio dei 12 pacchetti torna uguale")

# ---------------------------------------------------------------- 3. dentro il reflector
class Rete:
    def __init__(self, specs, voice_mode=4, bridge=True):
        self.r = random.Random(11)
        self.now = 0
        self.core = rv.ReflectorCore(1000, voice_mode, 5000, lambda: self.r.getrandbits(32), bridge=bridge)
        self.cl = {}
        for cid, caps in specs:                       # caps None = client v2
            key = bytes([cid]) * 16
            self.core.add_client(cid, key, f"n{cid}", f"CALL{cid}")
            ext = rv.V3_MAGIC + bytes([1, caps]) if caps is not None else b""
            link = nl.NodeLink(cid, 1000, key, 100 + cid, lambda: self.r.getrandbits(32), ext=ext)
            self.cl[cid] = {"link": link, "addr": ("127.0.0.1", 40000 + cid), "rx": []}
        self.step(100, 60)

    def _to_client(self, cid, d):
        c = self.cl[cid]
        rx = c["link"].on_datagram(d, self.now)
        if rx.kind == nl.PACKET_OK:
            c["rx"].append(rx.packet)
        for rep in rx.replies:
            self._to_core(cid, rep)

    def _to_core(self, cid, d):
        for to, b in self.core.on_datagram(self.cl[cid]["addr"], d, self.now):
            for k, c in self.cl.items():
                if c["addr"] == to:
                    self._to_client(k, b)

    def step(self, ms=100, n=1):
        for _ in range(n):
            self.now += ms
            for cid, c in self.cl.items():
                m = c["link"].maintenance(self.now)
                if m:
                    self._to_core(cid, m)
            for to, b in self.core.tick(self.now):
                for k, c in self.cl.items():
                    if c["addr"] == to:
                        self._to_client(k, b)

    def send(self, cid, wire):
        self._to_core(cid, self.cl[cid]["link"].make_packet(wire))

    def take(self, cid):
        x, self.cl[cid]["rx"] = self.cl[cid]["rx"], []
        return x


FULL = rv.CAP_FRAMES | rv.CAP_DIRECTORY | rv.CAP_VOICE
OLD = rv.CAP_FRAMES | rv.CAP_DIRECTORY
net = Rete([(2, None), (3, None), (4, FULL), (5, FULL), (6, OLD)])
check(net.core.clients[4].caps & rv.CAP_VOICE and not net.core.clients[6].caps & rv.CAP_VOICE, "il reflector legge la capacita' VOCE dichiarata nei KEEPALIVE")
for c in (2, 3, 4, 5, 6):
    net.take(c)


def v3frames(pkts):
    return [x for x in (vs.dec(p) for p in pkts if p[0] >> 4 == 3 and len(p) > 1 and p[1] == fm.SUB["VOCE"]) if x]


def v2voice(pkts):
    return [p for p in pkts if (p[0] >> 4) == 2 and (p[0] & 15) == 4]


for p in v2_turn(0x0A0A, "IK5PWR", pos7, 8):
    net.send(2, p); net.step(50)
r3, r4, r5, r6 = net.take(3), net.take(4), net.take(5), net.take(6)
check(len(v2voice(r3)) == 8 + 1 + 1 and all(p[4] & rv.FLAG_RELAYED for p in v2voice(r3)), "da un nodo v2 a un altro nodo v2: come prima (pacchetti v2 con RELAYED)")
check(len(v2voice(r6)) == len(v2voice(r3)) and not v3frames(r6), "un client V3 senza la capacita' VOCE riceve la voce come pacchetti v2, come prima")
f4, f5 = v3frames(r4), v3frames(r5)
check(len(f4) == 9 and len(f5) == 9 and not v2voice(r4) and not v2voice(r5), "i nodi V3 col ponte ricevono lo START piccolo e 8 frame V3, nessun pacchetto v2")
check(f4[0]["start"] and f4[0]["payload"] == b"" and f4[0]["call"] == "IK5PWR" and f4[-1]["last"] and f4[-1]["call"] == "IK5PWR" and all(x["relayed"] for x in f4) and [x["payload"] for x in f4[1:]] == [audio(i) for i in range(8)], "frame V3 con nominativo (START piccolo e ultimo), RELAYED e audio identico")
check(not net.core.talking, "a fine turno il canale si libera")
st = net.core.stats
check(st["bridge_v2_to_v3"] == 18, "contati 18 frame V3 consegnati (9 a ciascuno dei due nodi)")

# da un nodo V3 agli altri
for f in v3_turn("IU5HJU", {"loc": "JN53ab"}, 6):
    net.send(4, f); net.step(50)
r2, r3, r5, r6 = net.take(2), net.take(3), net.take(5), net.take(6)
check(len(v3frames(r5)) == 6 and all(x["relayed"] for x in v3frames(r5)), "V3 -> V3 col ponte: 6 frame, tutti RELAYED (nessun altro ripetitore li rimanda in aria)")
p2, p3 = v2voice(r2), v2voice(r3)
check(len(p2) == 7 and len(p3) == 7 and all(p[4] & rv.FLAG_RELAYED for p in p2) and vp.parse_v2_voice(p2[0])["call"] == "IU5HJU", "nodi v2: START + 6 pacchetti di audio, con nominativo, RELAYED aggiunto dal reflector")
check(len(v2voice(r6)) == 7, "il client V3 senza VOCE riceve la voce tradotta come pacchetti v2")
check([vp.parse_v2_voice(p)["audio"] for p in p2[1:]] == [audio(i) for i in range(6)], "audio identico byte per byte arrivando ai nodi v2")
check(not net.core.talking and net.core.stats["bridge_v3_to_v2"] >= 21, "canale libero a fine turno")

# un solo canale per tutti
net.take(2); net.take(4); net.take(5); net.take(6); net.take(3)
net.send(2, vp.enc_v2_voice(0x0B0B, 0, vp.FLAG_START | vp.FLAG_CALLSIGN | vp.FLAG_POSITION, call="IK5PWR", pos=pos7)); net.step(50)
net.send(2, vp.enc_v2_voice(0x0B0B, 1, 0, audio(1))); net.step(50)
net.send(4, vs.enc(0, audio(2), "IU5HJU", {"loc": "JN53ab"})); net.step(50)
net.take(5)
b_before = net.core.stats["voice_blocked"]
net.take(3)
net.send(4, vs.enc(1, audio(3), "IU5HJU", {"loc": "JN53ab"})); net.step(50)
check(net.core.stats["voice_blocked"] > b_before and not v2voice(net.take(3)), "mentre parla un nodo v2, la voce di un nodo V3 si scarta e si conta: un canale solo")
net.send(2, vp.enc_v2_voice(0x0B0B, 2, vp.FLAG_END, audio(4))); net.step(50)
net.take(3); net.take(5)
net.send(4, vs.enc(0, audio(5), "IU5HJU", {"loc": "JN53ab"}, last=True)); net.step(50)
check(len(v2voice(net.take(3))) == 2 and len(v3frames(net.take(5))) == 1, "finito il turno v2, un nodo V3 puo' parlare")

# V3 senza capacita' VOCE: non puo' inserire voce V3; il ponte spento con il modo 1
net.take(2); net.take(3)
before = net.core.stats["v3_refused"]
net.send(6, vs.enc(0, audio(1), "IU5HJU", {"loc": "JN53ab"})); net.step(50)
check(net.core.stats["v3_refused"] == before + 1 and not v2voice(net.take(2)), "un client V3 senza la capacita' VOCE non puo' inserire voce V3 (rifiutato)")
before = net.core.stats["v3_refused"]
net.send(4, vs.enc(0, audio(7), "IU5HJU", {"loc": "JN53ab"}, radio_only=True)); net.step(50)
check(net.core.stats["v3_refused"] == before + 1 and not v2voice(net.take(2)), "un frame «solo radio» arrivato al reflector non si inoltra (il nodo non lo porta in rete)")
d_ro = vs.dec(vs.enc(0, audio(1), "IU5HJU", {"loc": "JN53ab"}, radio_only=True))
check(d_ro and d_ro["radio_only"] and not d_ro["relayed"] and d_ro["payload"] == audio(1) and not vs.dec(vs.enc(0, audio(1), "IU5HJU", {"loc": "JN53ab"}))["radio_only"], "il bit «solo radio» (bit 6 del flag) si legge e non rovina il resto del frame")
net2 = Rete([(2, None), (4, FULL)], voice_mode=1)
check(not net2.core.bridge and not net2.core.clients[4].link.ext[3] & rv.CAP_VOICE, "con il modo voce 1 (Codec2 1200) il ponte e' spento e non si offre")
net3 = Rete([(2, None), (4, FULL)], bridge=False)
net3.take(2); net3.take(4)
net3.send(2, vp.enc_v2_voice(1, 0, vp.FLAG_START | vp.FLAG_CALLSIGN, call="IK5PWR")); net3.step(50)
net3.send(2, vp.enc_v2_voice(1, 1, vp.FLAG_END, audio(0))); net3.step(50)
check(len(v2voice(net3.take(4))) == 2 and not v3frames(net3.cl[4]["rx"]), "ponte spento (opzione): il reflector si comporta come prima")

print("ponte della voce v2 <-> V3: " + ("tutte le prove passate" if not fails else f"{fails} FALLITE"))
sys.exit(1 if fails else 0)
