# VoLoRa Chat (app separata, in sviluppo)

App Android **nuova e separata** da `app/` (che resta com'e', con il suo `appId` `it.iu5hju.volora3` e il suo workflow `build.yml`): qui `appId` **`it.iu5hju.volora3chat`**, nome **VoLoRa Chat**. Le due app si installano una accanto all'altra (stessa chiave di firma, letta da `app/signing/`, mai modificata).

**Regola ferma: funziona SENZA Internet** (CLAUDE.md, 21/12/2026). Tutto sta nell'APK; `tests/run_offline.js` blocca ogni richiesta di rete e fallisce se la pagina ne tenta una.

Stato (21/12/2026): **schermate vere sopra la memoria dei messaggi** (passo 2): elenco delle chat, conversazione, nuova chat, testi «in coda», bozze, esportazione e importazione, cancellazione; esempio caricabile dal menu. La scheda NON e' collegata (passo 3) e il vocale non c'e' ancora (passo 4). Memoria: `web/store.js` (IndexedDB dietro uno strato) e `web/routing.js`. Prove: `node app-chat/tests/test_store.js`, `app-chat/tests/run_store_browser.js` e `app-chat/tests/run_offline.js` (tutte senza rete).

Prove sul PC: `node app-chat/tests/run_offline.js` (serve `playwright`). L'APK si compila solo in CI (`.github/workflows/app-chat.yml`): artefatto `volora3-chat-apk` e pre-release fissa `chat-dev` (`https://github.com/IU5HJU/VoLoRa-v3/releases/download/chat-dev/VoLoRa-Chat.apk`).
