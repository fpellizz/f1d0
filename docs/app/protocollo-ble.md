# Protocollo BLE e lavoro firmware per l'app Android di F1d0

| | |
|---|---|
| **Data** | 2026-12-14 |
| **Autore** | Fabio Pellizzaro (con Claude Code) |
| **Ambiente** | Waveshare ESP32-C6-LCD-1.47 (8 MB, niente PSRAM), ESP-IDF v6.1.1, NimBLE, LVGL 9.2 — schede «Figaro» e «Luna», un telefono Android (Pixel) |
| **Oggetto** | Progetto (non implementazione) del canale Bluetooth LE tra firmware e app Android companion, abbinamento con QR, token per l'API HTTP |
| **Stato** | Proposta — niente codice scritto, niente misure fatte. I valori non verificati sono segnati `TODO: confermare` |

## Sintesi delle decisioni

| Tema | Decisione proposta |
|---|---|
| Trasporto | **Ibrido**: HTTP sulla Wi-Fi di casa per tutto ciò che fa la pagina web (parità completa, zero duplicazioni); **BLE GATT** solo per notifiche del telefono, stato in tempo reale, comandi rapidi, scoperta dell'IP e abbinamento |
| OTA | Solo HTTP (2,4 MB via BLE ≈ 3–10 min e heap a rischio: escluso) |
| Wi-Fi di una scheda nuova | Nessun cambio firmware: l'app legge il **QR Wi-Fi già esistente** e si collega all'AP di setup con `WifiNetworkSpecifier`, poi usa `/api/scan` + `/api/config` su `192.168.4.1`. Provisioning BLE rimandato |
| GATT | Nuovo servizio 128 bit `f1d00010-…` con 5 caratteristiche: `INFO` (JSON, lettura), `STATUS` (binario 20 B, read + notify), `CMD` (binario, write), `NOTIFY` (binario, write), `AUTH` (sfida/token). Tutte **cifrate e autenticate** (LESC + MITM), solo telefoni legati |
| Connessione | **Persistente** (Android `autoConnect`), intervallo chiesto dalla scheda 0,5–1 s; `MAX_CONNECTIONS` resta **1** per scheda; l'app tiene una connessione per ognuna delle due schede |
| Advertising | Il faro degli amici diventa **connettibile** (`ADV_IND`, stessi dati) con **filtro accept list** = telefoni dell'app; niente extended advertising |
| Abbinamento | QR `f1d0://p?...` sul display (tasto tenuto 10 s o pulsante nella pagina) con **segreto monouso**; legame **LESC Numeric Comparison** (codice a 6 cifre sul display, conferma col tasto) + prova HMAC del segreto → la scheda consegna il **token dell'app** via BLE |
| Token HTTP | Nuovo `app_tok` per app (header `X-F1d0-App`), accettato anche da `/api/notify`. Obbligatorio solo se si attiva la nuova opzione **«Proteggi la pagina»**: senza, il token identifica l'app ma non è un confine di sicurezza (detto chiaramente) |
| Flash | ≈ 8–14 KB stimati: **entra nel build 4 MB** (oggi ≈ 29 KB liberi) ma lo lascia a ≈ 15–20 KB. `TODO: confermare` con `idf.py size` |
| Heap | ≈ +1–2 KB fissi all'avvio, +0,5–2 KB durante la connessione (stima). Da misurare prima di chiudere il lavoro |

---

## 1. Ripartizione dei trasporti

### 1.1 Cosa passa da dove

| Funzione (pagina web di oggi) | Trasporto | Motivo |
|---|---|---|
| Stato del cucciolo: umore, bisogni, scena, notte/pisolino | **BLE `STATUS` (notify)** + HTTP `/api/status` per i dettagli | Aggiornamento istantaneo senza polling; lo schermo «cucciolo» dell'app vive di questo |
| Coccole, gioco, sorpresa, scene, umore forzato, info a display | **BLE `CMD`** (fallback HTTP `/api/act`, `/api/mood`, `/api/info`) | Latenza bassa, funziona anche se la LAN isola i client |
| Notifiche (mail, messaggi, chiamate, fine chiamata) | **BLE `NOTIFY`** (fallback HTTP `/api/notify`) | Decisione già presa: il telefono è vicino e legato; non dipende dalla Wi-Fi del telefono |
| Ricordi, carattere, diario | HTTP `/api/status`, `/api/diary` | Payload grandi (diario 24 voci), letti di rado; `STATUS` porta un contatore `diary_seq` che dice all'app quando rileggere |
| Impostazioni (nome, animale, colore, display, LED, notte, luogo/fuso, info automatica) | HTTP `/api/config` | Già complete e validate in `web.c`; duplicarle in GATT raddoppierebbe codice e test |
| Reti Wi-Fi salvate, scansione | HTTP `/api/networks`, `/api/scan` | Password: restano sul canale già usato dalla pagina (vedi §5 per i limiti) |
| Telefono BT / Wi-Fi («Accoppia», «Questo è il mio telefono») | HTTP `/api/ble`, `/api/phone` | Con l'app, «Accoppia» è sostituito dal flusso QR (§4); `/api/phone` resta |
| Amici | HTTP `/api/friends` | Lista e gestione, nessuna urgenza |
| Versione, sistema, meteo | HTTP `/api/version`, `/api/status`; versione anche in `INFO` | |
| **Aggiornamento OTA** | **Solo HTTP** `/api/ota` | Vedi §1.2 |
| Wi-Fi di una scheda senza rete | **AP di setup + HTTP** | Vedi §1.3 |
| Scoperta di IP / nome host | **BLE `INFO` e `STATUS`** | mDNS `.local` su Android non è affidabile (`TODO: confermare` sul Pixel); con BLE l'app ha sempre l'IP aggiornato |

Regola per l'app: **BLE per «adesso» e per le cose piccole, HTTP per le pagine e le cose grandi**. Se la scheda è raggiungibile solo via BLE (telefono fuori dalla Wi-Fi di casa, LAN dell'ufficio con client isolation), l'app mostra la schermata del cucciolo e le azioni rapide, e disabilita le altre con un messaggio gentile.

### 1.2 Perché niente OTA via BLE

- Immagine ≈ 2,4 MB. Throughput GATT realistico sul C6 con Wi-Fi attivo e coex: 5–15 KB/s (`TODO: confermare`) → 3–8 minuti, contro i 40–60 s dell'HTTP attuale.
- Durante un OTA l'heap scende già a ≈ 35 KB (download GitHub) / ≈ 60 KB (upload): sommarci i buffer mbuf del BLE è un rischio inutile.
- Servirebbe un secondo percorso di scrittura in `ota.c` con le stesse verifiche (magic, chip, `project_name`, SHA, pressione lunga). Codice in più nel build 4 MB.

### 1.3 Wi-Fi di una scheda nuova o spostata

Oggi, in modalità setup, **il BLE è spento** (`main.c:1008`, per non contendere la radio all'AP). Proposta per l'app, **senza modifiche al firmware**:

1. l'utente tiene premuto il tasto (o è il primo avvio: i QR girano da soli) → la scheda mostra il QR `WIFI:T:WPA;S:F1d0-XXXX;P:…;;`;
2. l'app lo legge e si collega con `WifiNetworkSpecifier` (Android 10+; rete locale senza internet, `bindProcessToNetwork`);
3. `GET /api/scan`, `POST /api/config` verso `http://192.168.4.1` (con `X-F1d0: 1`) → la scheda riavvia sulla rete di casa;
4. l'app passa all'abbinamento (§4) appena l'utente mostra il QR dell'app.

Provisioning via BLE (componente `wifi_provisioning` o caratteristica dedicata): **rimandato**. Costerebbe flash (che nel 4 MB non c'è) e richiederebbe BLE acceso in setup, con il problema del canale già documentato (scan → AP fuori canale).

### 1.4 Due schede insieme

- Ogni scheda ha il proprio legame con il telefono (chiavi diverse) e **una sola connessione** (`CONFIG_BT_NIMBLE_MAX_CONNECTIONS=1`): basta perché l'unico client è il telefono, le schede tra loro parlano solo via faro non connettibile.
- L'app tiene **due connessioni GATT** in contemporanea (Android ne regge diverse, tipicamente 7 — `TODO: confermare` sul Pixel) e due «profili» con `pet_id`, nome, indirizzo BLE, token.
- Una notifica del telefono va **a tutte le schede collegate** (scelta per scheda nelle impostazioni dell'app). Ogni scheda la deduplica per `seq`.
- Nuovo comando `CMD FIND` («Dov'è?»): la scheda fa `surprised` + lampeggio del LED, per capire quale delle due è quale.

---

## 2. Servizio GATT

### 2.1 UUID

Base già usata da `ble_presence.c`: `f1d0XXXX-6a1b-4c3e-9d2f-5e8b7c6a4d30`.

| Elemento | UUID | Proprietà | Sicurezza |
|---|---|---|---|
| Servizio di legame (esistente) | `f1d00001-…` | — | — |
| ↳ caratteristica di legame (esistente) | `f1d00002-…` | read | enc (resta per compatibilità con il flusso nRF Connect) |
| **Servizio app** (nuovo) | `f1d00010-…` | primario | — |
| ↳ `INFO` | `f1d00011-…` | read | enc + authen |
| ↳ `STATUS` | `f1d00012-…` | read, notify | enc + authen |
| ↳ `CMD` | `f1d00013-…` | write (con risposta) | enc + authen + app autorizzata |
| ↳ `NOTIFY` | `f1d00014-…` | write (con risposta) | enc + authen + app autorizzata |
| ↳ `AUTH` | `f1d00015-…` | read, write | enc + authen |

Flag NimBLE: `BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_READ_AUTHEN` e `…_WRITE_ENC | …_WRITE_AUTHEN`. «App autorizzata» = il peer ha un record app (§4.5); è un controllo applicativo nel callback, errore ATT `0x83`.

> Nota: `ENC` in NimBLE chiede solo un collegamento cifrato, che anche un pairing non legato darebbe. Il «solo legati» lo garantisce la connessione stessa: fuori dalla finestra di abbinamento il controller accetta connessioni solo dall'accept list e il firmware chiude ogni peer non legato (§3).

### 2.2 Formati: binario per ciò che è frequente, JSON per ciò che è raro

- `STATUS`, `CMD`, `NOTIFY`, `AUTH`: **binario**, primo byte = versione del formato. Pochi byte, nessun parser JSON nel firmware (oggi `web.c` scrive JSON con `snprintf` ma non ne legge).
- `INFO`: **JSON piccolo** (≤ 200 B), letto una volta per connessione, estendibile senza cambiare versione. L'MTU negoziato (`CONFIG_BT_NIMBLE_ATT_PREFERRED_MTU=256`, l'app chiede `requestMtu(247)`) lo fa stare in una lettura; altrimenti NimBLE serve la lettura lunga da solo.
- Interi little-endian, stringhe UTF-8 senza terminatore precedute dalla lunghezza.

### 2.3 `INFO` (read)

```json
{"p":"1.0","fw":"v0.18.0","id":"1a2b3c4d","name":"Figaro","animal":"cat",
 "color":"b15cff","host":"figaro","ip":"192.168.1.20","net":1,"apps":1}
```

| Campo | Significato |
|---|---|
| `p` | versione del protocollo `MAJOR.MINOR` (§2.8) |
| `fw` | `esp_app_get_description()->version` |
| `id` | `friends_own_id()` in esadecimale (stesso id del faro) |
| `name`, `animal`, `color` | da `settings_get()` |
| `host`, `ip`, `net` | da `net_get_status()`: nome mDNS, IPv4, stato (0 nessuna rete, 1 connessa, 2 setup) |
| `apps` | numero di app collegate |

### 2.4 `STATUS` (read + notify), 20 byte, versione 1

| Offset | Tipo | Campo |
|---|---|---|
| 0 | u8 | versione = 1 |
| 1 | u8 | umore (id di protocollo, tabella §2.7) |
| 2 | u8 | modo umore: 0 auto, 1 forzato a tempo, 2 forzato fino ad «auto» |
| 3 | u8 | scena in corso (id di protocollo, 0 = nessuna) |
| 4–6 | u8 ×3 | energia, affetto, divertimento (0–100) |
| 7 | u8 | flag: b0 notte, b1 pisolino, b2 telefono vicino, b3 chiamata che squilla, b4 AP di setup, b5 OTA in corso, b6 Wi-Fi connessa, b7 pannello a schermo |
| 8 | u8 | età: 0 cucciolo, 1 giovane, 2 adulto |
| 9 | u8 | amici vicini |
| 10 | i8 | RSSI Wi-Fi |
| 11 | u8 | riservato (0) |
| 12–15 | u8 ×4 | IPv4 (ordine di rete), 0 se nessuna |
| 16–17 | u16 | `diary_seq`: cambia a ogni nuova voce del diario → l'app rilegge `/api/diary` |
| 18–19 | u16 | `status_seq`: incrementato a ogni notifica |

Notifica **al cambiamento**, con coalescenza di almeno 1 s (un timer sul task NimBLE confronta l'istantanea con l'ultima inviata). Nessun heartbeat: la connessione stessa dice che la scheda è viva.

### 2.5 `CMD` (write con risposta)

| Op | Byte | Effetto | Funzione firmware |
|---|---|---|---|
| `0x01` MOOD | `01 mood mode dur_s(u16)` | umore forzato; `mood=0xFF` = torna ad auto | `app_set_manual_mood()` |
| `0x02` POKE | `02 what` (1 coccola, 2 gioco, 3 sorpresa, 4 scheda, 5 QR) | come il tasto | `app_poke(BUTTON_*)` |
| `0x03` SCENE | `03 scene` (id di protocollo) | scena | `app_play_scene()` |
| `0x04` INFO | `04 secs` | schermata info | `app_show_info()` |
| `0x05` FIND | `05` | «Dov'è?»: sorpreso + LED che lampeggia 3 s | nuova, in `main.c` |

Esito nella risposta di scrittura: `0` ok, poi errori ATT applicativi (§2.8). Le funzioni `app_*` sono quelle che già usa `web.c` e si possono chiamare da altri task (`TODO: confermare` che nessuna blocchi: il callback GATT gira sul task host di NimBLE e non deve aspettare).

### 2.6 `NOTIFY` (write con risposta), ≤ 45 byte

| Offset | Tipo | Campo |
|---|---|---|
| 0 | u8 | versione = 1 |
| 1 | u8 | tipo: 1 mail, 2 messaggio, 3 chiamata, 4 fine chiamata (= `notify_type_t`) |
| 2–3 | u16 | `seq` dell'app (dedup dopo una riconnessione) |
| 4 | u8 | `from_len` (≤ 23) |
| 5… | bytes | mittente |
| … | u8 | `app_len` (≤ 15) |
| … | bytes | nome dell'app |

- Il firmware chiama `notify_post(type, from, app)`: stesse regole di coalescenza, rate limit e squillo di `/api/notify`.
- **Icona dell'app** (formato invariato, versione 1): il campo `app` identifica l'app. Per le app note l'app Android manda un id stabile (`KnownApp.id`: `WhatsApp`, `Telegram`, `Instagram`, `Messenger`, `Facebook`, `Signal`, `Messages`, `Gmail`, `Outlook`); il firmware (`notify_app_kind()` in `notify.c`) riconosce anche i nomi di pacchetto (`com.whatsapp`, `org.telegram.messenger`, …) senza distinguere maiuscole, e per un'app nota gli occhi diventano un'icona evocativa nei suoi colori (non il logo); app sconosciuta = busta / fumetto generici. Lo stesso vale per `app` in `/api/notify`.
- Dedup: ultimi 8 `seq` per connessione; un duplicato risponde `0` senza riaccodare.
- I font del display non hanno accenti: **l'app traslittera** (è → e, ñ → n) prima di inviare, è più gentile del `?` che mette `notify_post()`.
- Privacy: l'app offre per ogni app sorgente «mostra mittente / solo tipo» (il display è visibile a chi passa).
- Si usa la scrittura **con** risposta: costo trascurabile, e l'app sa se la scheda l'ha presa (altrimenti riprova o passa all'HTTP).

### 2.7 Id di protocollo stabili

Gli enum interni (`face_mood_t`, `face_scene_t`) cambiano quando si aggiungono scene. Il protocollo **non li espone direttamente**: `ble_app.c` ha due tabelle id-di-protocollo ↔ enum, con id mai riusati (nuove scene in coda). Stessi nomi testuali della pagina (`yawn`, `stretch`, …, `cuckoo`, `bubble`, `peek`) in un'appendice del documento dell'app; l'app li legge anche da `INFO` in futuro se servisse.

### 2.8 Versioni ed errori

- `INFO.p` = `MAJOR.MINOR`. MINOR: campi o comandi in più (l'app ignora ciò che non conosce, il firmware risponde `0x80` a un op sconosciuto). MAJOR: formato incompatibile → **nuovo UUID di servizio** (`f1d00020-…`), il vecchio resta per una release.
- Ogni payload binario porta la sua versione nel primo byte.

| Errore ATT | Significato |
|---|---|
| `0x80` | versione o op non supportati |
| `0x81` | parametri non validi |
| `0x82` | occupato (OTA in corso, setup, pannello OTA a schermo) |
| `0x83` | app non autorizzata (manca la prova di `AUTH`) |
| `0x05` / `0x0F` (standard) | autenticazione / cifratura insufficiente: l'app deve rifare l'abbinamento |

---

## 3. Advertising connettibile, connessioni, costi

### 3.1 Un solo advertising, connettibile e filtrato

Oggi: faro amici **non connettibile** (`BLE_GAP_CONN_MODE_NON`, 1 s, 100 ms nei burst) e, solo durante la finestra di 2 min, advertising connettibile generico (il faro si ferma). Con `CONFIG_BT_NIMBLE_EXT_ADV=n` c'è **un solo set** di advertising.

| Opzione | Pro | Contro | Scelta |
|---|---|---|---|
| A. Extended advertising, 2 set (faro + connettibile) | separazione netta | flash e RAM in più, cambia gli eventi di scansione, da riprovare con gli amici | no |
| B. Alternare faro / connettibile a tempo | semplice | amici e riconnessione più lenti | no |
| **C. Faro `ADV_IND` connettibile con filtro** | stessi dati (≤ 31 B, il faro non usa i flag AD), gli amici non vedono differenze, riconnessione ≤ 1 s | dipende dall'accept list con RPA (vedi sotto) | **sì** |

Dettagli dell'opzione C in `beacon_start()`:

- `conn_mode = BLE_GAP_CONN_MODE_UND` quando: c'è almeno un'app collegata, nessuna connessione attiva, BLE non in pausa per OTA. Altrimenti `NON` come oggi.
- `filter_policy = BLE_HCI_ADV_FILT_CONN` (scan da chiunque, connessioni solo dall'accept list); accept list (`ble_gap_wl_set()`) = indirizzi d'identità dei telefoni con record app. Con la risoluzione degli indirizzi attiva nel controller (NimBLE carica gli IRK nella resolving list al sync, `CONFIG_BT_LE_LL_RESOLV_LIST_SIZE=4`) le RPA del Pixel vengono confrontate con l'identità. **`TODO: confermare`** sul controller del C6 che accept list + RPA funzioni in advertising.
- **Ripiego** se non funziona: nessun filtro; in `BLE_GAP_EVENT_CONNECT`, se il peer non è legato e la finestra è chiusa → `ble_gap_terminate()` subito; più di 5 sconosciuti al minuto → 60 s di faro non connettibile (anti-DoS dell'unico posto).
- Durante la finestra di abbinamento: come oggi (generico, nome e UUID), ma il nome GAP diventa **il nome del cucciolo** (oggi `"F1d0"` per tutte le schede: con due schede Android le mostra uguali). `ble_svc_gap_device_name_set()` al cambio nome, insieme a `net_set_hostname()`.
- In scan response (gratis con `ADV_IND`, chiesta solo da scanner attivi): UUID del servizio app, così l'app la riconosce anche in una scansione. Gli amici fanno scansione passiva e non la chiedono.

### 3.2 Rifiutare legami nuovi fuori dal flusso

| Punto | Oggi | Proposta |
|---|---|---|
| Connessione di un peer non legato, finestra chiusa | impossibile (non connettibile) | filtrata dal controller; nel ripiego, `ble_gap_terminate()` |
| `BLE_GAP_EVENT_REPEAT_PAIRING` | cancella il vecchio legame e riprova sempre | solo a finestra aperta; altrimenti `BLE_GAP_REPEAT_PAIRING_IGNORE` (un estraneo non deve poter far cancellare un legame) |
| Legame senza MITM (Just Works) | accettato | a finestra aperta: accettato per la sola presenza (compatibilità), ma **non** dà accesso al servizio app (le caratteristiche chiedono `AUTHEN`) |
| `ENC_CHANGE` | chiude la finestra se legato | chiude la finestra solo dopo la prova `AUTH` (o dopo un legame «solo presenza» dal flusso vecchio) |

### 3.3 Connessione e riconnessione

- L'app usa `connectGatt(..., autoConnect=true)` e un servizio in primo piano / `CompanionDeviceManager` (dettagli nel documento dell'app). Persistente perché una chiamata deve arrivare in < 1–2 s: una connessione al volo costa 1–5 s.
- Dopo la connessione la scheda chiede (`ble_gap_update_params`) intervallo **500–1000 ms**, latenza 0, timeout di supervisione 6 s. Android in genere accetta richieste del periferico in questo intervallo (`TODO: confermare` sul Pixel, che potrebbe tenere 30–50 ms con app in primo piano).
- Riconnessione: con faro a 1 s il telefono si ricollega in ≈ 1–3 s dopo un riavvio della scheda o un rientro in portata.
- **Presenza**: un telefono connesso e legato = «vicino». In `ble_presence.c` aggiornare `last_seen_us` a ogni connessione e periodicamente con `ble_gap_conn_rssi()` (il Pixel connesso potrebbe smettere di essere visto in scansione).
- OTA: la connessione resta; `ble_presence_pause()` ferma la scansione come oggi, `CMD` risponde `0x82`. `TODO: confermare` con una misura che il link a 1 s non rallenti il download (atteso trascurabile).

### 3.4 Costi stimati (da misurare)

| Voce | Stima | Note |
|---|---|---|
| Heap fisso del servizio (registro attributi, ≈ 12 attributi in più) | +0,5–1 KB | allocato a `ble_gatts_start()` |
| Strutture di connessione host/controller | ≈ 0 in più | dimensionate su `MAX_CONNECTIONS=1` all'avvio, già pagate (la finestra di oggi le usa) — `TODO: confermare` per il controller |
| Durante la connessione (mbuf in volo, CCCD, stato app) | +0,5–2 KB | i pool mbuf (`MSYS_1` 12×128, `MSYS_2` 24×320, ≈ 9 KB) sono già allocati |
| Buffer dell'app (istantanea, dedup, sfida) | < 200 B statici | |
| `CONFIG_BT_NIMBLE_MAX_CCCDS` | 4 → **8** | 2 caratteristiche notificabili × legami |
| Corrente | trascurabile su USB | eventi di connessione a 1 s ≈ decine di µA medi lato BLE, contro ≈ 80–100 mA di display + Wi-Fi (`docs/battery.md`) |

**Come misurare** (prima e dopo, stessa scheda, 30 min per fase):

1. `heap_caps_get_free_size(MALLOC_CAP_8BIT)`, `heap_caps_get_minimum_free_size()`, `heap_caps_get_largest_free_block()` loggati ogni 10 s e su `CONNECT` / `DISCONNECT` / MTU exchange; esposti anche in `/api/version` (campo `heap_min` esistente o nuovo).
2. Fasi: (a) senza app; (b) app connessa e ferma; (c) app connessa + 1 notifica/s per 5 min; (d) app connessa + OTA da GitHub; (e) app connessa + meteo + ricarica della pagina (il caso che ha portato a `v0.16.1`).
3. Facoltativo: `CONFIG_BT_LE_USED_MEM_STATISTICS_ENABLED=y` in un build di prova.
4. Soglia di accettazione: minimo durante OTA ≥ 30 KB e blocco massimo ≥ 24 000 B prima dei TLS (vincolo di `v0.14.1`).

---

## 4. Abbinamento con il QR

### 4.1 Quando appare il QR dell'app

| Ingresso | Comportamento |
|---|---|
| Tasto tenuto 10 s | il ciclo diventa: [QR Wi-Fi di setup, se l'AP è attivo] → QR pagina → **QR app** (25 s l'uno); qualsiasi pressione chiude |
| Pagina web → Impostazioni → «Collega l'app» | `POST /api/app` `action=pair`: mostra subito il QR app |
| App già collegata, «aggiungi un altro telefono» | stesso pulsante della pagina |

Mostrare il QR app **apre la finestra di abbinamento** (3 min) e genera un segreto nuovo. Il segreto esiste solo sul display: chi è in LAN può aprire la finestra dalla pagina, ma senza vedere lo schermo non va avanti.

### 4.2 Formato dell'URI

```
f1d0://p?v=1&i=1a2b3c4d&a=e83dc1d27208&h=figaro&k=Q2Vf8sK1mZpX0aLr3tYw9A
```

| Parametro | Contenuto | Note |
|---|---|---|
| `v` | versione del formato QR | |
| `i` | `pet_id` (8 hex) | lo stesso del faro: l'app riconosce la scheda anche negli annunci |
| `a` | indirizzo d'identità BLE (12 hex) | `ble_hs_id_copy_addr()`; il C6 usa l'indirizzo pubblico (`TODO: confermare` il tipo con `s_own_addr_type`). L'app si connette diretta senza scansione |
| `h` | nome host mDNS | solo un suggerimento; l'IP vero arriva da `INFO` |
| `k` | segreto monouso 128 bit, base64url (22 caratteri) | `esp_fill_random()`; scade con la finestra; usato una volta |

- ≈ 75 caratteri → QR versione 4–5 (33–37 moduli): a 150 px sono ≈ 4 px per modulo, leggibile da vicino (`TODO: confermare` con la fotocamera del Pixel; il QR della pagina, simile, oggi si legge).
- Niente nome del cucciolo né IP nel QR (cambiano; più corto = più leggibile). Niente token HTTP nel QR: un QR fotografato non deve dare accesso permanente.
- Schema `f1d0://`: l'app registra l'intent filter, così anche la fotocamera di sistema apre l'app.

### 4.3 Metodo di legame: perché Numeric Comparison

| Metodo | Fattibile? | Protezione MITM | Esperienza |
|---|---|---|---|
| Just Works (oggi) | sì | **no** | nessuna conferma |
| Passkey: la scheda mostra 6 cifre, si digitano sul telefono | sì (`DISPLAY_ONLY`) | sì | digitare 6 cifre |
| **Numeric Comparison**: stesso numero su display e telefono, «Abbina» sul telefono + **pressione breve del tasto** | sì (`DISPLAY_YESNO`, il tasto fa da «sì») | **sì** | due tocchi, il cucciolo «ti riconosce» |
| LESC OOB (dati OOB nel QR) | **no per un'app normale**: su Android `createBond` con dati OOB è API di sistema (`TODO: confermare` su Android 15/16) | sì | la migliore, ma non disponibile |

Scelta: **LESC Numeric Comparison** + prova applicativa del segreto del QR (§4.4). Configurazione in `ble_presence_init()`:

```c
ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_YESNO;
ble_hs_cfg.sm_mitm   = 1;
ble_hs_cfg.sm_sc     = 1;
/* BLE_GAP_EVENT_PASSKEY_ACTION, action == BLE_SM_IOACT_NUMCMP:
 *   show PANEL_PAIR_CODE with ev->passkey.params.numcmp; a short press posts an event to the
 *   host task that calls ble_sm_inject_io(conn, &(struct ble_sm_io){.action = BLE_SM_IOACT_NUMCMP,
 *   .numcmp_accept = 1}); 30 s without a press = reject */
```

Effetto collaterale voluto: anche il vecchio flusso «Accoppia» con nRF Connect diventa Numeric Comparison (il telefono ha display e sì/no).

### 4.4 Sequenza completa

```
App                                   F1d0
 |  legge QR (i, a, k)                 |  QR app a schermo, finestra 3 min, k in RAM
 |-- connect(a) ---------------------->|  CONNECT (finestra aperta: accettato)
 |-- requestMtu(247) ----------------->|
 |<====== LESC Numeric Comparison ====>|  PANEL_PAIR_CODE «123456 — premi il tasto se è uguale»
 |  utente tocca «Abbina»              |  utente preme il tasto → numcmp_accept
 |<-------- legame (LTK, IRK) -------->|  ENC_CHANGE: authenticated + bonded
 |-- read AUTH ----------------------->|  [ver=1, stato=1 «serve prova», nonce 16 B]
 |-- write AUTH [ver, mac 16 B] ------>|  mac = HMAC-SHA256(k, "f1d0-pair" | nonce | pet_id come 8 hex minuscoli)[0..15]  (senza l'indirizzo del telefono: Android non lo espone)
 |                                     |  ok → record app {id_addr, token, etichetta}, k distrutto, finestra chiusa
 |-- read AUTH ----------------------->|  [ver=1, stato=2, token 16 B]
 |-- read INFO, subscribe STATUS ----->|  faccia felice + arcobaleno, voce nel diario
```

- Prova sbagliata o assente entro 60 s dal legame → `ble_store_util_delete_peer()` + disconnessione. Tre prove sbagliate → finestra chiusa e segreto distrutto.
- Alle connessioni successive il legame autenticato basta: `AUTH` in lettura restituisce `stato=2` + token (utile se l'app perde i suoi dati ma il legame Android resta). Se invece si perde il legame (app reinstallata, «Dimentica» nelle impostazioni Bluetooth), si rifà il QR.
- Migrazione del Pixel già legato con Just Works (presenza): le caratteristiche `AUTHEN` falliscono → l'app chiede di mostrare il QR; con la finestra aperta la scheda accetta il ri-abbinamento (`REPEAT_PAIRING`). Se Android non lo rifà da solo, l'utente toglie «F1d0» dai dispositivi Bluetooth (`TODO: confermare` il comportamento del Pixel).

### 4.5 Record delle app e token HTTP

NVS, namespace `f1d0`, blob `apps` (max 2 record, uno per telefono):

| Campo | Dimensione |
|---|---|
| indirizzo d'identità del telefono + tipo | 7 B |
| token app (128 bit, mostrato come 32 hex) | 16 B |
| etichetta (modello del telefono, dall'app, ASCII) | 16 B |
| data di creazione (epoch) | 4 B |

Uso del token nell'HTTP:

- Header **`X-F1d0-App: <32 hex>`** su ogni richiesta dell'app (le POST portano anche `X-F1d0: 1`).
- `gated()` in `web.c` lo controlla: token presente e valido → richiesta «app»; presente e sbagliato → `403` (nessun ripiego silenzioso).
- `/api/notify`: un token app valido soddisfa anche `token_ok()`; `ntf_tok` resta per le app di automazione.
- Nuovo `/api/app`: `GET` elenco (etichetta, data, mai il token), `POST action=pair|remove|lock` (`remove` cancella record **e** legame BLE).

**Onestà sul token obbligatorio**: finché la pagina web funziona con il solo `X-F1d0: 1`, chiedere il token all'app non protegge nulla (chi vuole usa la pagina). Proposta in due passi:

1. **Fase 1** (con l'app): token per identificare/revocare l'app, nessun obbligo.
2. **Fase 2**, impostazione **«Proteggi la pagina»** (`app_lock` in `settings`): ogni `/api/*` vuole un token. La pagina lo ottiene leggendo un QR «pagina protetta» sul display (`http://<host>/#t=<token web>`, il frammento non va nei log né nelle richieste) e lo salva in `localStorage`; un token «web» separato, revocabile dalla pagina stessa. Uscita di sicurezza: tasto tenuto 10 s → QR con un token web nuovo (chi ha la scheda in mano può sempre rientrare).

---

## 5. Sicurezza

### 5.1 Minacce

| Minaccia | Dove | Oggi | Con questo progetto |
|---|---|---|---|
| Comandi dalla LAN dell'ufficio (umore, scene, impostazioni, OTA da file) | LAN | chiunque in LAN | uguale in fase 1; bloccato in fase 2 con «Proteggi la pagina» |
| Sniffing HTTP (token, password Wi-Fi in `/api/config`) | LAN | in chiaro | **resta in chiaro**: niente HTTPS sul firmware (heap). Il token HTTP è leggibile da chi intercetta la LAN |
| Furto del legame durante la finestra (MITM, estraneo che si abbina) | BLE | Just Works: possibile | Numeric Comparison + tasto + segreto del QR |
| Sniffing del BLE | BLE | link cifrato solo durante il legame | tutto cifrato (LESC, AES-CCM); notifiche e token mai in chiaro via radio |
| Estraneo che occupa l'unica connessione | BLE | n/a | accept list nel controller; ripiego con chiusura immediata + backoff |
| Replay di notifiche | BLE | n/a | link cifrato + dedup per `seq` |
| Far cancellare un legame (repeat pairing) | BLE | possibile sempre | solo a finestra aperta |
| Tracciamento della scheda | BLE | `pet_id` fisso nel faro | invariato: traccia la scheda, non il telefono (il Pixel usa RPA) |
| Contenuto delle notifiche a schermo | fisico | mittente visibile | opzione «solo tipo» nell'app |
| Dump della flash | fisico | NVS in chiaro (salvo password Wi-Fi nel vault) | **non protetti**: LTK/IRK di NimBLE, token app, `ntf_tok`. Protezione vera = NVS encryption (brucia eFuse, non fatta) |

### 5.2 Cosa è protetto e cosa no

- **Protetto**: canale BLE tra scheda e telefono (cifrato, autenticato, legato con conferma fisica); abbinamento (serve vedere lo schermo e premere il tasto); revoca per telefono.
- **Non protetto**: traffico HTTP sulla LAN (in chiaro); API senza «Proteggi la pagina»; chi ha la scheda in mano (flash leggibile, tasto per rientrare). Accettabile per un giocattolo personale; da scrivere nel README.

---

## 6. Lavoro sul firmware

### 6.1 File

| File | Modifica | Righe stimate |
|---|---|---|
| `firmware/main/ble_app.c/.h` (nuovo) | servizio GATT `f1d00010`, callback, codifica `STATUS`/`INFO`, decodifica `CMD`/`NOTIFY`, sfida `AUTH` (HMAC-SHA256 con PSA, già nel build per `wifi_vault.c`), tabelle id ↔ enum, timer di notifica sul task host | 500–700 |
| `firmware/main/app_link.c/.h` (nuovo, o dentro `ble_app.c`) | record app in NVS, token, segreto del QR, finestra | 150–250 |
| `firmware/main/ble_presence.c` | registrare anche i servizi di `ble_app`; faro `ADV_IND` + accept list; IO cap `DISPLAY_YESNO` + MITM; `PASSKEY_ACTION`/numcmp; `REPEAT_PAIRING` solo a finestra aperta; chiusura dei non legati; `ble_gap_update_params`; presenza da connessione + `ble_gap_conn_rssi`; nome GAP = nome del cucciolo; eventi verso `ble_app` (connect/disconnect/subscribe) | +150–250 |
| `firmware/main/panel.c/.h` | `PANEL_QR_APP` (riusa `lv_qrcode`), `PANEL_PAIR_CODE` (6 cifre grandi + «premi il tasto») | +60–100 |
| `firmware/main/main.c` | terzo QR nel ciclo dei 10 s; pressione breve durante `PANEL_PAIR_CODE` = conferma; `CMD FIND`; `diary_seq` | +60–100 |
| `firmware/main/web.c` | `X-F1d0-App` in `gated()`; `/api/app`; `token_ok()` accetta il token app; (fase 2) `app_lock` | +100–150 |
| `firmware/main/web/index.html` | Impostazioni → «App»: collega, elenco, scollega, (fase 2) proteggi | +60–100 (IT/EN) |
| `firmware/main/settings.c/.h` | `app_lock` (fase 2) | +10 |
| `firmware/main/mind.c` | contatore `diary_seq` (o derivato dal numero di voci) | +5 |
| `firmware/sdkconfig.defaults` | `CONFIG_BT_NIMBLE_MAX_CCCDS=8`; il resto invariato (`MAX_CONNECTIONS=1`, `EXT_ADV=n`, `SM_SC=y`) | 1 |
| `README.md`, `CLAUDE.md` | documentazione | — |

### 6.2 Flash

- Build 4 MB (`build-4mb`, 2026-12-14 10:21): partizione `0x1F0000` = 2 031 616 B, `f1d0.bin` = 2 002 528 B → **29 088 B liberi**. Il working tree del branch attuale ha modifiche non committate: il numero va rifatto sul build finale.
- Stima del canale app: 8–14 KB (`-Os` nel 4 MB; SM LESC, PSA, `lv_qrcode` già presenti; niente extended advertising, niente parser JSON). **Entra**, lasciando ≈ 15–20 KB.
- Rischio: ogni funzione futura si contende quei KB. Proposta: macro `F1D0_HAS_BLE_APP` (default 1) per poterlo spegnere nel 4 MB se servirà spazio; controllo `idf.py -B build-4mb size` a ogni release. `TODO: confermare` la stima con `idf.py size-components` dopo l'implementazione.

### 6.3 RAM

Vedi §3.4: atteso +1–3 KB a regime (heap libero oggi ≈ 87 KB, minimo ≈ 65–70 KB). Il punto critico resta l'OTA da GitHub (≈ 35 KB): misurare la fase (d).

### 6.4 Rischi

| Rischio | Mitigazione |
|---|---|
| Accept list + RPA non funziona in advertising sul controller del C6 | ripiego §3.1 (chiusura immediata + backoff), deciso con un test di mezza giornata prima del resto |
| Il Pixel non accetta intervalli di connessione lunghi | accettare l'intervallo del telefono: costo radio comunque piccolo; misurare il download OTA |
| Coex Wi-Fi/BLE: connessione + scansione 10 % + faro | gli eventi di connessione sono brevi; misurare RSSI/perdite Wi-Fi e la latenza del faro tra Figaro e Luna (oggi 1–4 s) |
| Callback GATT che blocca il task host | regola già scritta in `ble_presence.c`: solo code/eventi, niente attese |
| Pressione del tasto durante il codice confusa con «coccola» | durante `PANEL_PAIR_CODE` il tasto fa solo «conferma»; poi 1 s di silenzio |
| Due telefoni / reinstallazione dell'app | max 2 record; `remove` dalla pagina; legami orfani tolti da `refresh_peers()` se senza record app e senza presenza |
| Heap durante OTA | soglia §3.4; in caso di problemi, disconnettere l'app all'inizio dell'OTA (la riconnessione dopo il riavvio è automatica) |

### 6.5 Piano di test

1. **Host** (come il test RPA): codifica/decodifica di `STATUS`, `CMD`, `NOTIFY` con casi limite (lunghezze 0, massime, oltre), HMAC di `AUTH` contro un vettore calcolato in Python.
2. **nRF Connect** sul Pixel: abbinamento Numeric Comparison con il tasto; letture/scritture di ogni caratteristica; errori `0x80`–`0x83`; scrittura senza legame → rifiutata.
3. **Estraneo**: un secondo telefono/scanner prova a connettersi a finestra chiusa → nessuna connessione (o chiusa subito nel ripiego); repeat pairing a finestra chiusa → ignorato.
4. **Faro**: Figaro con app connessa, Luna vede ancora annunci, messaggi e gioco della palla con le latenze di oggi.
5. **Riconnessione**: riavvio della scheda, telefono fuori portata e ritorno, Bluetooth spento/acceso: tempo di riconnessione.
6. **Notifiche**: raffica di 10 messaggi (coalescenza «x10»), chiamata + fine chiamata (latenza < 1 s), duplicati dopo riconnessione.
7. **Heap**: le cinque fasi del §3.4 su entrambe le schede.
8. **4 MB**: build con `sdkconfig.defaults.4mb`, dimensione, avvio e abbinamento su un'immagine 4 MB.
9. **Regressione**: pagina web completa, presenza BLE del vecchio legame, OTA (file e GitHub) con app connessa, rollback.

### 6.6 Ordine proposto

1. Spike: faro `ADV_IND` + accept list con RPA (decide §3.1).
2. Servizio `ble_app` con `INFO`/`STATUS`/`CMD`/`NOTIFY` dietro il legame esistente (Just Works) per sbloccare l'app.
3. Numeric Comparison, QR, `AUTH`, record app, token HTTP.
4. Misure, 4 MB, documentazione → release `v0.18.0`.
5. Fase 2: «Proteggi la pagina».

## 7. Domande aperte

- Il Pixel accetta un intervallo di connessione di 0,5–1 s richiesto dal periferico? (`TODO: confermare`)
- Accept list con RPA in advertising sul controller del C6? (`TODO: confermare`, spike al punto 1)
- Android rifà da solo il legame quando la scheda chiede MITM su un legame Just Works esistente? (`TODO: confermare`)
- «Proteggi la pagina» va fatta subito con l'app o dopo?
- Le notifiche vanno a tutte e due le schede o a una scelta? (proposta: scelta per scheda nell'app, default tutte)
