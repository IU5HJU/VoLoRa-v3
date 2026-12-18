#include "../src/photo_trim.h"
#include "testing.h"

using namespace v3::photo;

int main() {
  uint16_t out[32];
  {   // fino a 10 foto non si cancella niente
    Item it[10]; for (int i = 0; i < 10; i++) it[i] = {static_cast<uint16_t>(100 + i), static_cast<uint32_t>(i + 1)};
    CHECK(pickToDelete(it, 10, kKeep, out, 32) == 0 && "10 foto: niente da cancellare");
    CHECK(pickToDelete(it, 0, kKeep, out, 32) == 0 && "nessuna foto: niente");
  }
  {   // 13 foto: le 3 con il numero piu' basso
    Item it[13]; for (int i = 0; i < 13; i++) it[i] = {static_cast<uint16_t>(500 - i), static_cast<uint32_t>(i + 1)};     // id decrescenti, ma l'ordine e' il numero di arrivo
    const size_t k = pickToDelete(it, 13, kKeep, out, 32);
    CHECK(k == 3 && out[0] == 500 && out[1] == 499 && out[2] == 498 && "si cancellano le 3 arrivate per prime (numero basso), non quelle con l'id basso");
  }
  {   // le foto senza numero (vecchie, seq 0) vanno via per prime; a parita' l'id basso
    Item it[12] = {{7, 0}, {3, 0}, {9, 5}, {10, 6}, {11, 7}, {12, 8}, {13, 9}, {14, 10}, {15, 11}, {16, 12}, {17, 13}, {18, 14}};
    const size_t k = pickToDelete(it, 12, kKeep, out, 32);
    CHECK(k == 2 && out[0] == 3 && out[1] == 7 && "due vecchie senza numero: prima l'id 3, poi il 7");
  }
  {   // il tetto dell'elenco di uscita
    Item it[20]; for (int i = 0; i < 20; i++) it[i] = {static_cast<uint16_t>(i + 1), static_cast<uint32_t>(i + 1)};
    CHECK(pickToDelete(it, 20, kKeep, out, 4) == 4 && out[0] == 1 && out[3] == 4 && "se l'elenco d'uscita e' piu' corto si dicono solo i primi");
    CHECK(pickToDelete(it, 20, 25, out, 32) == 0 && "keep maggiore del numero: niente");
  }
  TEST_MAIN_END();
}
