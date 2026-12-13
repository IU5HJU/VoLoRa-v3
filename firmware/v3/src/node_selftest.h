// AUTOTEST del nodo (06/12/2026): esegue da solo, a tempo virtuale, i percorsi principali del guscio (node_shell.h) con porte automatiche e dice ok/FALLITO per ogni controllo. Serve per provare il firmware
// del nodo su una scheda SENZA radio (comando PROVA in main_nodo.cpp: gli oggetti sono file veri sulla SD); lo stesso codice gira anche sul PC (tests/test_node_selftest.cpp). STUDIO: mai eseguito su una scheda.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

#include "node_shell.h"

namespace v3 {
namespace node {

struct SelfTestEnv {
  void (*makeObj)(uint16_t id, uint32_t bytes);     // crea l'oggetto sulla SD (un file)
  bool (*objExists)(uint16_t id);
  void (*removeObj)(uint16_t id);
  uint64_t (*sdFree)();
  uint64_t (*sdTotal)();
  void (*log)(bool ok, const char* msg);
};

namespace st_detail {
struct AutoPorts : Ports {
  const SelfTestEnv* env;
  bool net = true, fwdOk = true, lastVia = false;
  int texts = 0, fwds = 0, sends = 0, cqSends = 0, delivered = 0, removed = 0;
  char lastText[96] = "";
  explicit AutoPorts(const SelfTestEnv* e) : env(e) {}
  bool voiceBusy() override { return false; }
  bool sendText(const char* t) override { texts++; std::snprintf(lastText, sizeof(lastText), "%s", t); return true; }
  bool online() override { return net; }
  uint64_t sdFree() override { return env->sdFree(); }
  uint64_t archiveTotal() override { return env->sdTotal(); }
  void removeObject(uint16_t id) override { removed++; env->removeObj(id); }
  void dataListen(const char*) override {}
  void dataStop() override {}
  void sendObject(uint16_t, const char* to) override { sends++; if (!to[0]) cqSends++; }
  Res sendResult() override { return Res::Ok; }
  void forward(const char*, const char*, uint16_t, uint32_t, bool viaNet) override { fwds++; lastVia = viaNet; }
  Res forwardResult() override { return fwdOk ? Res::Ok : Res::Fail; }
  void notifyDelivered(const char*, const char*) override { delivered++; }
};
}  // namespace st_detail

// Ritorna il numero di controlli falliti.
inline int runSelfTest(const SelfTestEnv& env, int* total = nullptr) {
  int n = 0, bad = 0;
  auto chk = [&](bool c, const char* m) { n++; if (!c) bad++; env.log(c, m); };
  using st_detail::AutoPorts;

  {   // A. percorso di NA: la mobile manda, il nodo inoltra via rete, riceve l'avviso di consegna e lo dice al mittente
    AutoPorts p(&env); std::unique_ptr<Shell> sp_(new Shell("IU5HJU/N", &p)); Shell& s = *sp_;
    s.onText("V3 IU5HJU>IU5HJU/N IMG 38KB", 0.0); s.step(0.5);
    chk(std::strstr(p.lastText, "NO") == nullptr && std::strstr(p.lastText, "SI") != nullptr, "A1 richiesta della mobile: risposta SI");
    s.step(1.0); s.onSessionStarted();
    env.makeObj(100, 5000);
    chk(s.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 100, 5.0) && s.store().count() == 1, "A2 oggetto con destinatario finale: in archivio");
    s.step(6.0); s.step(7.0);
    chk(p.fwds == 1 && p.lastVia && s.store().entry(0).st == nodestore::St::Forwarded, "A3 inoltro via rete e attesa dell'avviso di consegna");
    s.onDeliveredNotice("IU5HJU", "IK5PWR", 100.0); s.step(101.0);
    chk(std::strstr(p.lastText, "consegnato") == nullptr, "A4 senza il mittente a portata il nodo non parla");
    s.onHeard("IU5HJU", 200.0); s.step(201.0);
    chk(std::strstr(p.lastText, "IU5HJU: consegnato a IK5PWR") != nullptr && s.store().count() == 0 && !env.objExists(100), "A5 mittente risentito: «consegnato a IK5PWR», file cancellato dalla SD");
  }
  {   // B. senza Internet e senza risposta: ritentativi a scalare
    AutoPorts p(&env); p.net = false; p.fwdOk = false; std::unique_ptr<Shell> sp_(new Shell("IU5HJU/N", &p)); Shell& s = *sp_;
    env.makeObj(101, 3000);
    s.onObjectReceived("IU5HJU", "IK5PWR", 3000, 2, 101, 0.0);
    for (double t = 0; t <= 1300; t += 10) s.step(t);
    chk(p.fwds == 3 && !p.lastVia, "B1 senza rete: tentativi a 0, 10 e 20 minuti, solo radio");
    s.step(1500.0);
    chk(p.fwds == 3, "B2 nessun tentativo a raffica fra uno e l'altro");
    s.store().drop(0); p.removeObject(101);
  }
  {   // C. CQ via nodo: una sola volta
    AutoPorts p(&env); std::unique_ptr<Shell> sp_(new Shell("IU5HJU/N", &p)); Shell& s = *sp_;
    env.makeObj(102, 4000);
    s.onObjectReceived("IU5HJU", "CQ", 4000, 2, 102, 0.0);
    for (double t = 1; t <= 60; t += 1) s.step(t);
    chk(p.cqSends == 1 && s.store().count() == 0 && !env.objExists(102), "C1 CQ: una trasmissione dopo l'avviso, oggetto cancellato");
    for (double t = 100; t <= 4000; t += 50) s.step(t);
    chk(p.cqSends == 1, "C2 il CQ non si ripete");
  }
  {   // D. nodo di destinazione: avvisa la destinataria, lei accetta, scarica, il nodo lo dice all'altro nodo
    AutoPorts p(&env); std::unique_ptr<Shell> sp_(new Shell("IK5PWR/N", &p)); Shell& s = *sp_;
    env.makeObj(103, 5000);
    s.onHeard("IK5PWR", 0.0); s.onObjectReceived("IU5HJU", "IK5PWR", 5000, 2, 103, 0.0, true);
    s.step(1.0); s.step(2.0);
    chk(std::strstr(p.lastText, "V3 IK5PWR/N>IK5PWR IMG 5KB IU5HJU") != nullptr, "D1 la richiesta del nodo dice da chi viene l'oggetto");
    s.onText("V3 IK5PWR>IK5PWR/N SI", 3.0); s.step(4.0); s.step(5.0); s.step(8.0); s.step(9.0);
    chk(p.sends == 1 && p.delivered == 1 && s.store().count() == 0 && !env.objExists(103), "D2 la destinataria accetta: consegnato, l'altro nodo avvisato, file cancellato");
  }
  {   // E. NET spento: solo radio anche con Internet
    AutoPorts p(&env); std::unique_ptr<Shell> sp_(new Shell("IU5HJU/N", &p)); Shell& s = *sp_;
    env.makeObj(104, 2000);
    s.onObjectReceived("IU5HJU", "IK5PWR", 2000, 2, 104, 0.0, false, true);
    s.step(1.0);
    chk(p.fwds == 1 && !p.lastVia, "E1 NET spento: l'inoltro e' solo radio anche con il nodo online");
    s.store().drop(0); p.removeObject(104);
  }
  {   // F. archivio pieno: si fa posto
    AutoPorts p(&env); std::unique_ptr<Shell> sp_(new Shell("IU5HJU/N", &p)); Shell& s = *sp_;
    for (uint16_t i = 0; i < nodestore::Store::kN; i++) { env.makeObj(static_cast<uint16_t>(200 + i), 1000); s.onObjectReceived("IU5HJU", "IK5PWR", 1000, 2, static_cast<uint16_t>(200 + i), i); }
    chk(s.store().count() == nodestore::Store::kN, "F1 16 oggetti in archivio");
    env.makeObj(300, 1000);
    chk(!s.onObjectReceived("IU5HJU", "IK5PWR", 1000, 2, 300, 100.0) && !env.objExists(300), "F2 indice pieno: il diciassettesimo non si tiene e il file si cancella");
    for (int i = 0; i < nodestore::Store::kN; i++) { const nodestore::Entry e = s.store().entry(i); if (e.st != nodestore::St::Free) { env.removeObj(e.id); } }
  }
  if (total) *total = n;
  return bad;
}

}  // namespace node
}  // namespace v3
