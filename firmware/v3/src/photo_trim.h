// Il nodo tiene soltanto le ultime N foto (17/12/2026, richiesta dell'autore): le piu' vecchie si cancellano. Qui la SCELTA di quali (nucleo senza SD, tests/test_photo_trim.cpp).
// Ordine = numero di arrivo (`seq`, scritto nel file .txt a fianco dell'oggetto, cresce a ogni foto e si ricorda fra i riavvii); una foto senza numero (arrivata prima di questa regola) vale 0 = la piu' vecchia.
// A parita' di numero si cancella prima l'id piu' basso.
#pragma once
#include <cstddef>
#include <cstdint>

namespace v3 {
namespace photo {

constexpr size_t kKeep = 10;            // foto tenute

struct Item { uint16_t id; uint32_t seq; };

// Mette in `out` gli id da cancellare: tutte le foto tranne le `keep` piu' recenti. Ritorna quanti. `n` foto in `items` (non ordinate); l'ordine di `items` non cambia.
inline size_t pickToDelete(const Item* items, size_t n, size_t keep, uint16_t* out, size_t cap) {
  if (n <= keep) return 0;
  size_t del = n - keep, found = 0;
  bool used[256] = {false};
  if (n > 256) return 0;                                  // troppi: non si tocca niente (il chiamante limita l'elenco)
  for (size_t round = 0; round < del && found < cap; round++) {
    size_t best = n;
    for (size_t i = 0; i < n; i++) {
      if (used[i]) continue;
      if (best == n || items[i].seq < items[best].seq || (items[i].seq == items[best].seq && items[i].id < items[best].id)) best = i;
    }
    if (best == n) break;
    used[best] = true; out[found++] = items[best].id;
  }
  return found;
}

}  // namespace photo
}  // namespace v3
