# Architettura dell'app Android di F1d0

| | |
|---|---|
| **Data** | 2026-12-14 |
| **Autore** | Fabio Pellizzaro (con Claude Code) |
| **Oggetto** | Progetto (non implementazione) dell'app Android «compagna» di F1d0 |
| **Firmware di riferimento** | branch `feature/finish-line` (dopo `v0.17.1`): API di `firmware/main/web.c`, pagina `firmware/main/web/index.html` |
| **Documento collegato** | `docs/app/protocollo-ble.md` (protocollo GATT, scritto in parallelo; qui solo l'astrazione del trasporto) |
| **Stato** | proposta, da approvare |

## Sintesi

| Scelta | Decisione proposta |
|---|---|
| Linguaggio / UI | Kotlin 2.x + Jetpack Compose + Material 3, tema «coccoloso» proprio |
| SDK | `minSdk 31` (Android 12), `targetSdk` = ultima stabile al momento del build (oggi 35/36 — TODO: confermare) |
| Architettura | un modulo `:app` con package a strati (`ui` / `domain` / `data`), MVVM + `StateFlow`, DI con Hilt |
| Trasporti | `PetRepository` sopra due `PetTransport`: **HTTP** (API esistente, Wi-Fi di casa) e **BLE GATT** (notifiche + stato rapido) |
| Associazione | scansione del **QR mostrato dal display** (CameraX + ML Kit barcode, offline) → `CompanionDeviceManager` per il legame BLE |
| Notifiche → F1d0 | `NotificationListenerService` filtrato per app + chiamate dalla notifica del dialer; si invia solo **app + tipo (+ mittente opzionale)**, mai il testo |
| Persistenza | DataStore (preferenze), Room (cuccioli associati, coda notifiche), segreti cifrati con Android Keystore |
| Distribuzione | APK firmato nelle GitHub Releases di `fpellizz/f1d0`, sorgente in `android/` nello stesso repo; F-Droid/Play eventualmente dopo |
| Sforzo stimato | ≈ 6–8 settimane-uomo per la parità con la pagina web + notifiche (vedi §9) |

---

## 1. Requisiti

Dalla richiesta dell'utente:

1. App Android «carina e coccolosa»: al posto delle emoji, **illustrazioni stile cartone animato/anime** degli animali.
2. Per ora **le stesse funzionalità della pagina web** (la pagina resta, almeno per ora).
3. Massima usabilità: **dashboard iniziale** con l'immagine del cucciolo e il suo stato; da lì pulsanti verso **«Gioca/coccole»**, **«Stati d'animo»**, **«Animazioni»**; **kebab menu** in alto a destra con **Impostazioni**, **Info**, **Utente**.
4. Canale **Bluetooth** verso la scheda (notifiche del telefono).
5. Associazione app ↔ F1d0 tramite **QR code**.

Vincoli di contesto: un solo proprietario, due schede (Figaro, Luna), telefono Google Pixel, iOS fuori scope. Lato scheda: ESP32-C6 senza PSRAM (heap ≈ 94 KB a regime, minimo ≈ 40 KB) → il firmware deve restare semplice, la complessità va nell'app.

## 2. Stack tecnologico

### 2.1 Scelte

| Area | Scelta | Motivo / alternative scartate |
|---|---|---|
| Linguaggio | Kotlin 2.x (K2), coroutine + `Flow` | standard Android; niente Java |
| UI | Jetpack Compose + Material 3 (BOM) | animazioni facili (rimbalzi, cuori, transizioni tra umori), theming completo; le View XML non hanno senso per un'app nuova. Flutter scartato: un solo target (Android), API di sistema pesanti (CDM, NotificationListener, BLE) più semplici in nativo |
| Navigazione | Navigation Compose (route tipizzate) | 1 activity, schermate come destinazioni |
| DI | Hilt (KSP) | standard per ViewModel/WorkManager/Service; alternativa più leggera: DI manuale con un `AppContainer` (accettabile vista la dimensione) |
| HTTP | OkHttp + Retrofit + `kotlinx.serialization` | l'API è piccola ma con form-urlencoded, upload binario con progresso (OTA) e timeout diversi per endpoint; Ktor client equivalente, OkHttp più diffuso su Android |
| Scoperta in LAN | `NsdManager` (mDNS) + IP memorizzato come fallback | il firmware pubblica già `_http._tcp` sulla porta 80 con hostname = nome del cucciolo (`net.c`), ma **senza TXT**: proposta firmware `_f1d0._tcp` con TXT `id=<pet_id>`, `v=<versione>` (TODO: confermare con chi fa il firmware) |
| BLE | API di piattaforma (`BluetoothGatt`) incapsulate in un client con coroutine (coda di operazioni seriale) | librerie (Nordic Kotlin BLE Library, Kable) valide: **Nordic** consigliata se si vuole evitare di scrivere la coda GATT a mano |
| Associazione BLE | `CompanionDeviceManager` (CDM) | vedi §4 |
| QR | CameraX + ML Kit Barcode Scanning **bundled** (modello nel APK, funziona offline e senza Play Services aggiornati) | ZXing (`zxing-android-embedded`) è l'alternativa 100% open source: preferibile se si punta a **F-Droid** (ML Kit è proprietario). Decisione: ML Kit ora, interfaccia `QrScanner` per poterlo sostituire |
| Persistenza | DataStore Preferences (impostazioni app), Room (cuccioli, coda notifiche, log invii) | Room serve per la coda con retry e per la lista multi-cucciolo |
| Segreti | token/segreti cifrati con chiave AES-GCM in **Android Keystore** (salvati in DataStore/Room come blob) | `EncryptedSharedPreferences` (security-crypto) è **deprecata** dal 2025: non usarla |
| Lavori in background | WorkManager (refresh periodico stato, retry notifiche non urgenti), `CompanionDeviceService` per la presenza BLE | |
| Immagini | `painterResource` per gli asset WebP in `res/drawable-nodpi`; Coil solo se in futuro si scaricano immagini | |
| Test | JUnit5/Kotest, Turbine (Flow), MockWebServer (HTTP), Compose UI test, Robolectric per i parser | |

### 2.2 SDK

| | Valore | Perché |
|---|---|---|
| `minSdk` | 31 (Android 12) | permessi BT moderni (`BLUETOOTH_SCAN`/`CONNECT`) senza ramo legacy sulla posizione, CDM con `startObservingDevicePresence`, SplashScreen API. Unico utente con Pixel aggiornato: abbassarlo non serve |
| `targetSdk` | ultima stabile (35 o 36) | obbligatorio per Play, e i comportamenti più restrittivi (FGS types, restricted settings) vanno comunque gestiti — TODO: confermare il livello al momento dello sviluppo |
| `compileSdk` | = target | |

## 3. Architettura dell'app

### 3.1 Strati e package

Un solo modulo Gradle `:app` all'inizio (app piccola, un autore); i package rispettano già i confini per poterli estrarre in moduli (`:core:transport`, `:feature:notify`, …) se crescono.

```
it.f1d0.app                      (TODO: confermare applicationId, es. io.github.fpellizz.f1d0)
├── ui/
│   ├── theme/            colori, tipografia arrotondata, forme, colore del cucciolo come accento
│   ├── dashboard/        home: immagine + stato + 3 pulsanti grandi + switcher cuccioli
│   ├── cuddle/           Gioca/coccole
│   ├── moods/            Stati d'animo
│   ├── scenes/           Animazioni
│   ├── settings/         Impostazioni (sotto-schermate)
│   ├── info/             Info + OTA
│   ├── user/             Utente: telefono, notifiche, cuccioli associati
│   ├── pairing/          scanner QR + flusso di associazione + provisioning Wi-Fi
│   └── components/       barre bisogni, chip umore, card, pulsanti «morbidi»
├── domain/
│   ├── model/            Pet, PetStatus, Needs, Mood, Scene, Friend, WifiNetwork, OtaState, ...
│   ├── PetRepository.kt  interfaccia usata dai ViewModel
│   └── usecase/          ForwardNotification, PairPet, RunOta, ...
├── data/
│   ├── transport/
│   │   ├── PetTransport.kt         interfaccia comune
│   │   ├── http/HttpTransport.kt   API esistente (/api/*)
│   │   └── ble/BleTransport.kt     GATT (protocollo-ble.md)
│   ├── discovery/        NsdManager, cache IP
│   ├── db/               Room: PetEntity, NotifyQueueEntity
│   ├── prefs/            DataStore
│   └── crypto/           Keystore wrapper
├── notify/
│   ├── F1d0NotificationListener.kt   NotificationListenerService
│   ├── NotificationClassifier.kt     pacchetto/categoria → mail|message|call|call_end
│   └── NotifyDispatcher.kt           invio a tutti i cuccioli, retry, ore silenziose
└── companion/
    └── F1d0CompanionService.kt       CompanionDeviceService (presenza BLE)
```

### 3.2 Astrazione del trasporto

I ViewModel parlano solo con `PetRepository`; il repository sceglie il trasporto per **capacità**, non per tipo.

```kotlin
interface PetTransport {
    val kind: Kind                       // HTTP, BLE
    val capabilities: Set<Capability>    // STATUS, QUICK_STATUS, ACT, MOOD, CONFIG, WIFI_SCAN, NETWORKS,
                                         // DIARY, FRIENDS, NOTIFY, OTA_UPLOAD, OTA_GITHUB, PHONE_WIFI, BLE_PAIR
    val availability: StateFlow<Availability>   // AVAILABLE, UNREACHABLE, UNKNOWN
    suspend fun status(): Result<PetStatus>
    suspend fun act(action: Action): Result<Unit>          // pet, play, random, stats, qr, scene:<name>
    suspend fun setMood(mood: MoodRequest): Result<Unit>   // mood + durata (10 s, 1 min, fino ad auto)
    suspend fun notify(event: NotifyEvent): Result<Unit>
    // ... config, networks, friends, diary, ota: solo HTTP (vedi tabella)
}

interface PetRepository {
    fun pets(): Flow<List<Pet>>
    fun status(petId: PetId): Flow<PetStatus?>             // cache + refresh
    suspend fun act(petId: PetId, action: Action): Result<Unit>
    // ...
}
```

Regole di instradamento:

| Operazione | Primo trasporto | Fallback | Note |
|---|---|---|---|
| Notifiche (`notify`) | BLE se connesso | HTTP `/api/notify` con token | latenza BLE ≈ 1–4 s già misurata tra schede (TODO: misurare telefono → scheda) |
| Stato rapido (bisogni, umore, sveglio/dorme) | BLE se connesso | HTTP `/api/status` | utile fuori casa / Wi-Fi assente |
| Azioni (coccole, gioco, scene, umore) | HTTP | BLE se il protocollo le prevede | TODO: confermare in `protocollo-ble.md` |
| Configurazione, reti Wi-Fi, amici, diario, versione, OTA | solo HTTP | — | payload grandi o rari: non vale la pena metterli su GATT (RAM della scheda) |

Il dettaglio di UUID, caratteristiche e formato dei messaggi **non** è definito qui: `BleTransport` implementa ciò che stabilisce `docs/app/protocollo-ble.md`.

### 3.3 Client HTTP

- Base URL per cucciolo: `http://<host>.local` se `NsdManager` lo risolve, altrimenti l'ultimo IP noto; aggiornamento dell'IP a ogni risoluzione riuscita e a ogni `/api/status` (`net.ip`).
- Ogni POST: `Content-Type: application/x-www-form-urlencoded`, header **`X-F1d0: 1`** (anti-CSRF richiesto da `web.c`); per `/api/notify` campo `token` se impostato.
- Cleartext HTTP verso la LAN: `network_security_config` con `cleartextTrafficPermitted` limitato… ma i domini `.local`/IP privati non si possono elencare per pattern → consentire cleartext globalmente e **vietarlo nel codice** verso host non privati (interceptor OkHttp che rifiuta host pubblici in `http`). HTTPS solo per `api.github.com`/Open-Meteo.
- Timeout: 5 s standard, 15 s per `/api/scan`, nessun timeout di scrittura per l'upload OTA (≈ 2,4 MB a 40–60 KB/s).
- Concorrenza: **una richiesta alla volta per scheda** (il server ha `max_open_sockets = 4` e `gated()` attende il meteo fino a 6 s): `Mutex` per cucciolo nel `HttpTransport`.
- Refresh dello stato: ogni 5 s con l'app in primo piano sulla dashboard (come la pagina), in pausa in background.

### 3.4 Modello dati persistente (Room)

| Entità | Campi principali |
|---|---|
| `PetEntity` | `petId` (id casuale del cucciolo, quello del faro amici `pet_id`), `name`, `animal`, `color`, `host`, `lastIp`, `bleAddress`, `cdmAssociationId`, `secretRef` (blob cifrato), `notifyEnabled`, `order`, `addedAt` |
| `NotifyQueueEntity` | `id`, `petId`, `type`, `app`, `from?`, `createdAt`, `attempts`, `expiresAt`, `state` |
| `NotifyLogEntity` | ultimi 50 invii (per la schermata Utente → Notifiche: «inviata a Luna via BLE 1,2 s») |

DataStore: lingua app (segue il sistema, sovrascrivibile come `f1d0.lang` nella pagina), cucciolo selezionato, app abilitate per l'inoltro, ore silenziose, «includi mittente».

## 4. Associazione via QR e CompanionDeviceManager

### 4.1 Contenuto del QR

Il display mostra già due QR (`panel.c`): Wi-Fi dell'AP di setup (`WIFI:T:WPA;S:…;P:…;;`) e pagina (`http://<host>/`). Si propone un **terzo QR «associa l'app»** (nuova azione, es. tasto tenuto 10 s → terza schermata, o `POST /api/act action=qr_app`), con URI:

```
f1d0://pair?v=1&id=<pet_id hex8>&n=<nome url-encoded>&a=<animal>&b=<ble mac>&h=<host>&ip=<ip>&k=<segreto base64url>
```

| Campo | Uso nell'app |
|---|---|
| `id` | chiave primaria del cucciolo, riconosce le ri-associazioni |
| `n`, `a` | dashboard subito popolata, prima ancora della prima chiamata |
| `b` | filtro `BluetoothDeviceFilter` per CDM (MAC identity del C6, TODO: confermare che il firmware usi un indirizzo pubblico/statico e non solo RPA) |
| `h`, `ip` | base URL HTTP |
| `k` | segreto condiviso: diventa il token di `/api/notify` e la chiave di autenticazione BLE definita in `protocollo-ble.md` |

Formato definitivo, durata del segreto e rotazione: TODO: confermare con `protocollo-ble.md`. Il QR contiene un segreto: mostrarlo solo su richiesta esplicita (tasto) e per al massimo 25 s, come gli altri QR.

L'app riconosce anche i due QR esistenti:
- `WIFI:…` di una scheda in **setup** → flusso di provisioning (§4.3);
- `http://…/` → associazione «solo HTTP» (senza BLE né segreto): utile con firmware vecchi, le notifiche vanno su HTTP senza token.

### 4.2 Flusso di associazione

1. Utente → «Aggiungi un cucciolo» → scanner (CameraX + ML Kit). Permesso `CAMERA` chiesto lì, con spiegazione.
2. Parse e validazione dell'URI (versione, lunghezze, host privato).
3. `CompanionDeviceManager.associate()` con `AssociationRequest` + `BluetoothLeDeviceFilter` sul MAC `b` e `setSingleDevice(true)`: il sistema mostra il suo dialogo «Collegare F1d0 Luna?» → nessun permesso di posizione, nessuna scansione fatta dall'app.
4. Bond BLE (`createBond()`): la scheda supporta già bonding + IRK per la presenza (`ble_presence.c`); **un unico bond** serve sia alla presenza del telefono sia al canale GATT. Oggi il bond richiede la finestra «Accoppia» di 2 min (`/api/ble action=pair`): l'app la apre via HTTP prima del passo 3 (TODO: confermare con `protocollo-ble.md` se il QR basta ad autorizzare il bond).
5. Prima chiamata HTTP `/api/status` + `/api/version` → salvataggio `PetEntity`.
6. Opzionale: «Questo è il mio telefono» via Wi-Fi (`/api/phone action=this`) proposto subito; nota: il Pixel usa un **MAC casuale per rete**, stabile per SSID salvato, quindi va bene (se l'utente abilita la randomizzazione «non persistente» smette di funzionare — TODO: confermare comportamento su Android 15/16).
7. `startObservingDevicePresence()` per l'associazione (§4.4).

### 4.3 Provisioning Wi-Fi di una scheda nuova

Con il QR `WIFI:` (scheda al primo avvio):
1. `WifiNetworkSpecifier` (SSID + password dal QR) + `ConnectivityManager.requestNetwork()` → il telefono si collega all'AP **senza perdere i dati mobili** e senza il problema «Accedi alla rete» descritto nel CLAUDE.md; il traffico va legato a quella `Network` (`network.socketFactory` in OkHttp).
2. `GET /api/scan` su `192.168.4.1` → lista reti → l'utente sceglie e inserisce la password.
3. `POST /api/config ssid=…&pass=…` (+ nome, animale, lingua, fuso, luogo in un colpo solo) → la scheda riavvia.
4. Rilascio della rete specifica, attesa su NsdManager del nuovo host → poi il QR di associazione (§4.1) sul display.

### 4.4 Perché CompanionDeviceManager

| Vantaggio | Dettaglio |
|---|---|
| Niente permesso di posizione e niente scansione propria | il dialogo di sistema fa la scoperta |
| **Presenza in background** | `startObservingDevicePresence()` + `CompanionDeviceService`: il sistema **sveglia e lega** l'app quando la scheda entra/esce dal raggio, anche se il processo era morto |
| Esenzioni background | con l'associazione l'app può chiedere `REQUEST_COMPANION_RUN_IN_BACKGROUND` / `REQUEST_COMPANION_USE_DATA_IN_BACKGROUND` e avviare un foreground service da background (`REQUEST_COMPANION_START_FOREGROUND_SERVICES_FROM_BACKGROUND`) |
| FGS `connectedDevice` | requisito soddisfatto dall'associazione CDM |
| Multi-dispositivo | un'associazione per scheda, con `associationId` salvato |

Limiti: l'osservazione della presenza dipende dagli advertisement della scheda (la scheda trasmette già il faro amici non connettibile ogni 1 s e l'advertising connettibile della presenza: TODO: confermare quale dei due vede CDM, vista la RPA); API cambiate tra Android 12 e 16 (`ObservingDevicePresenceRequest` da API 36) → incapsulare in `CompanionController`. TODO: confermare su un Pixel vero.

Strategia di connessione GATT proposta: **connessione su richiesta**, non persistente.
- Notifica da inoltrare → se la scheda è «presente» (CDM) connessione GATT (bonded, `autoConnect=false`), scrittura, disconnessione dopo 30 s di inattività.
- App in primo piano sulla dashboard → connessione tenuta per lo stato rapido.
- Motivo: un collegamento sempre aperto costa batteria al telefono e RAM alla scheda (NimBLE, heap ≈ 40 KB nei momenti peggiori). Da rivalutare se la latenza delle chiamate supera ~3 s.

## 5. Inoltro delle notifiche del telefono

Oggi la scheda accetta `POST /api/notify` con `type=mail|message|call|call_end`, `from`, `app`, `token` (`notify.c`, `web.c`): di notte lampeggia solo il LED, un tasto silenzia. L'app sostituisce Tasker/MacroDroid.

### 5.1 Sorgenti

| Evento | Sorgente proposta | Permessi | Alternativa |
|---|---|---|---|
| Mail | `NotificationListenerService`, pacchetti mail (Gmail `com.google.android.gm`, Outlook, K-9/Thunderbird…) o `category == email` | accesso notifiche (impostazione speciale) | — |
| Messaggio | idem, pacchetti messaggistica (Google Messages, WhatsApp, Telegram, Signal…) o `category == msg` / `MessagingStyle` | idem | — |
| Chiamata in arrivo | notifica del dialer con `category == call` e `Notification.CallStyle` (`isIncoming`) | idem (nessun permesso telefonico) | `TelephonyCallback.CallStateListener` con `READ_PHONE_STATE`: copre solo la SIM, non WhatsApp/Meet; il numero richiede anche `READ_CALL_LOG` |
| Fine chiamata | rimozione di quella notifica (`onNotificationRemoved`) o passaggio a «in corso» | idem | `CALL_STATE_IDLE` |

Raccomandazione: **solo NotificationListener**, un unico permesso, copre anche le chiamate VoIP. `TelephonyCallback` come opzione in Impostazioni se la classificazione del dialer risultasse inaffidabile (TODO: confermare con il dialer Google su Pixel).

Classificazione (`NotificationClassifier`): tabella pacchetto → tipo predefinita + scelta utente; si ignorano notifiche `ongoing` (tranne chiamate), di gruppo-sommario (`FLAG_GROUP_SUMMARY`), aggiornamenti della stessa chiave entro 60 s (anti-raffica: WhatsApp riemette la notifica a ogni messaggio), notifiche dell'app stessa.

### 5.2 Privacy

| Inviato alla scheda | Mai inviato |
|---|---|
| `type`, `app` (etichetta, es. «WhatsApp»), `from` (titolo della notifica = mittente) **solo se** l'utente lo abilita, troncato a 63 byte ASCII (il display non ha accenti: traslitterazione `à→a`) | testo, anteprime, allegati, numeri di telefono, chat di gruppo (il titolo di gruppo viene sostituito da «gruppo») |

- Niente persistenza del contenuto: in coda Room va solo ciò che verrà inviato.
- Il traffico HTTP è in chiaro in LAN (lo dice già la pagina): con il mittente abilitato, preferire BLE (cifrato dopo il bond).
- Dichiarazione chiara nella schermata di onboarding; nessuna telemetria, nessun servizio esterno.

### 5.3 Restrizioni Android 13–16

| Tema | Impatto | Gestione |
|---|---|---|
| **Restricted settings** (Android 13+) | per un APK installato fuori da uno store, Android **blocca** l'attivazione dell'accesso alle notifiche finché l'utente non va in *Info app → ⋮ → Consenti impostazioni con restrizioni* (Android 15 ha esteso la regola — TODO: confermare il percorso esatto su Android 15/16 Pixel) | schermata guidata con intent a `ACTION_APPLICATION_DETAILS_SETTINGS`, poi a `ACTION_NOTIFICATION_LISTENER_SETTINGS`; riconoscere lo stato e spiegare. Con F-Droid/Play il blocco non si applica o è diverso |
| `POST_NOTIFICATIONS` (13+) | serve per la notifica del foreground service e per avvisi dell'app | chiesto all'onboarding, l'app funziona anche senza (la notifica FGS resta nascosta) |
| Foreground service types (14+) | FGS BLE = `connectedDevice` | dichiarato nel manifest; avviato solo quando serve (dashboard aperta, OTA via BLE no) |
| Ottimizzazione batteria / Doze | in Doze la rete può essere sospesa; il listener resta legato ma l'HTTP può fallire | BLE via CDM non risente di Doze come la rete; chiedere l'esenzione (`REQUEST_IGNORE_BATTERY_OPTIMIZATIONS`) solo se i test mostrano perdite — con CDM spesso non serve |
| Notifiche sensibili (15+) | per i listener non fidati il sistema oscura contenuti come gli OTP | irrilevante: non leggiamo i testi |
| Permessi BT (12+) | `BLUETOOTH_CONNECT` (runtime); `BLUETOOTH_SCAN` **non** serve se la scoperta la fa CDM e la scansione amici resta sulla scheda | |

### 5.4 Consegna

```
onNotificationPosted → Classifier → (filtri utente, ore silenziose, dedupe)
   → NotifyDispatcher: per ogni cucciolo con notifyEnabled
        1. BLE se connesso o «presente» (CDM)  → write con risposta
        2. altrimenti HTTP /api/notify (token)
        3. fallito → NotifyQueueEntity, retry con backoff
```

| Regola | Valore proposto |
|---|---|
| Destinatari | **tutte** le schede associate con inoltro attivo (Figaro e Luna in parallelo, una coroutine per scheda) |
| Scadenza | `call`: 30 s (poi inutile); `call_end`: inviato solo se la `call` è arrivata; `mail`/`message`: 10 min |
| Retry | 3 tentativi, backoff 2 s / 10 s / 60 s; le code oltre la scadenza si scartano |
| Ore silenziose | opzione app (es. 23–7) che non invia nulla; di default **disattivata** perché la scheda di notte già mostra solo il LED e un tasto silenzia |
| Non disturbare | opzione «rispetta Non disturbare» (`NotificationListenerService.getCurrentInterruptionFilter()`) |
| Dove gira | direttamente nel `NotificationListenerService` (il sistema lo tiene legato); i retry differiti in WorkManager |

## 6. Multi-cucciolo

- Lista dei cuccioli in Room, ordinabile; **switcher** sulla dashboard: avatar tondi in alto (o swipe orizzontale tra le card dei cuccioli), il selezionato ricordato in DataStore.
- Ogni cucciolo ha il proprio trasporto HTTP/BLE e il proprio stato; la dashboard mostra un piccolo badge di raggiungibilità (Wi-Fi / BT / offline).
- Gli **amici** sono una funzione della scheda (`/api/friends`), non dell'app: l'app li mostra per il cucciolo selezionato e evidenzia quando un amico è anche un cucciolo associato all'app («Luna — anche lei è tua»).
- Rimozione: dissociazione CDM (`disassociate`), rimozione del bond, cancellazione segreto; facoltativo `/api/ble action=forget`.

## 7. Interfaccia e mappa delle funzionalità

### 7.1 Navigazione

```
Dashboard (start)
 ├─ [Gioca/coccole]   ├─ [Stati d'animo]   ├─ [Animazioni]
 └─ kebab ⋮ → Impostazioni · Info · Utente
Primo avvio / nessun cucciolo → Onboarding → Scanner QR
```

Dashboard: illustrazione grande dell'animale nell'**espressione corrente** (umore + sveglio/dorme/pisolino), nome, età e stadio, tre barre dei bisogni (energia, affetto, divertimento) con icone disegnate, meteo e ora della scheda in piccolo, tre pulsanti grandi (≥ 64 dp) per le sezioni. Pull-to-refresh. Tocco sull'immagine = carezza (scorciatoia).

### 7.2 Grafica «coccolosa»

| Tema | Proposta |
|---|---|
| Illustrazioni | per ognuno dei **12 animali** (`cat, dog, chick, koala, monkey, bunny, panda, hamster, fox, bear, penguin, piglet`) un set di pose: 9 umori (`idle, happy, surprised, sleepy, angry, sad, wink, suspicious, love`) + `asleep` + `nap` = **11 immagini × 12 = 132** |
| Stile | cartone animato/anime, contorno morbido, sfondo trasparente, palette pastello; disegni **originali** (nessun personaggio esistente) |
| Formato | WebP lossless/alpha, 512×512, `drawable-nodpi`; stima ≈ 40–80 KB l'una → 5–10 MB totali (accettabile; in alternativa caricare solo l'animale scelto da un file `assets/animals/<animal>.zip`) |
| Colore del cucciolo | `cfg.color` usato come accento del tema (bordi, barre, pulsanti), non ricolora le illustrazioni |
| Animazioni UI | Compose: piccolo «respiro» in idle, cuori che salgono alla carezza, arcobaleno dopo la carezza come sulla scheda |
| Licenza degli asset | compatibile con il repo Apache 2.0 (es. CC BY 4.0 o stessa licenza); se generate con strumenti AI, verificare i termini dello strumento — TODO: confermare origine e licenza delle illustrazioni (cartella `docs/app/art/`) |
| Accessibilità | `contentDescription` su ogni immagine, contrasto AA sui testi, supporto font grandi, niente informazione affidata solo al colore |

### 7.3 Mappa «pagina web → app»

Inventario fatto su `index.html` (4 schede `#home`, `#memories`, `#settings`, `#info`) e `web.c`.

| # | Funzione nella pagina | Endpoint | Schermata app | Trasporto |
|---|---|---|---|---|
| 1 | Icona dell'animale che segue l'umore, nome, umore attuale, sveglio/dorme | `GET /api/status` (`mood`, `asleep`, `manual`, `cfg.animal`, `cfg.name`) | **Dashboard** | HTTP / BLE |
| 2 | Bisogni energia/affetto/divertimento, pisolino | `/api/status` `pet.*` | **Dashboard** | HTTP / BLE |
| 3 | Accarezza | `POST /api/act action=pet` | **Gioca/coccole** (+ tocco sull'immagine) | HTTP / BLE |
| 4 | Gioca | `action=play` | **Gioca/coccole** | HTTP / BLE |
| 5 | Sorpresa (scena a caso) | `action=random` | **Gioca/coccole** e **Animazioni** | HTTP / BLE |
| 6 | Mostra ora/meteo sul display | `POST /api/info` | **Gioca/coccole** («Che ore sono?») | HTTP |
| 7 | Scheda statistiche / QR sul display | `action=stats`, `action=qr` | **Gioca/coccole** («Mostrami la tua scheda»); QR in **Utente → Cuccioli** | HTTP |
| 8 | Umore forzato (9 umori) con durata 10 s / 1 min / fino ad auto, pulsante «Auto» | `POST /api/mood mood=…&ms=10000|60000|0`, `mood=auto` | **Stati d'animo** (griglia di illustrazioni + selettore durata) | HTTP / BLE |
| 9 | 17 scene: `yawn, stretch, look, fly, doze, dizzy, sneeze, roll, read, fart, confetti, hiccup, shiver, drink, cuckoo, bubble, peek` | `POST /api/act action=<scena>` | **Animazioni** (card illustrate) | HTTP / BLE |
| 10 | Giocare insieme: palla a un amico | `POST /api/friends ball=<id>` | **Gioca/coccole** → «Gioca con un amico» | HTTP |
| 11 | Ricordi: contatori (carezze, giochi, moscerini, puzzette, ritorni, assenza più lunga, nascita, età, stadio) | `/api/status` `pet.*` | **Dashboard → card «Ricordi»** (scheda espandibile) | HTTP |
| 12 | Carattere (4 tratti) | `pet.character`, `pet.traits` | **Dashboard → Ricordi** | HTTP |
| 13 | Diario (24 voci, testi italiani tradotti lato pagina) | `GET /api/diary` | **Dashboard → Ricordi → Diario** (stessa traduzione lato app) | HTTP |
| 14 | Nome del cucciolo (ASCII), animale | `POST /api/config name=…&animal=…` | **Impostazioni → Il cucciolo** | HTTP |
| 15 | Colore (10 preset + personalizzato) | `config color=rrggbb` | **Impostazioni → Il cucciolo** | HTTP |
| 16 | Luminosità, info automatica, LED acceso, LED di notte | `config bright, info_auto, led_on, led_night` | **Impostazioni → Display e LED** | HTTP |
| 17 | Fascia notte (da/a) | `config night_from, night_to` | **Impostazioni → Notte** | HTTP |
| 18 | Luogo: ricerca città (Open-Meteo geocoding dal telefono), lat/lon manuali, fuso (preset + POSIX TZ) | `config place, lat, lon, tz` | **Impostazioni → Luogo e ora** (geocoding chiamato dall'app) | HTTP |
| 19 | Lingua della pagina (IT/EN) | `config lang` + `localStorage` | **Impostazioni → Lingua**: lingua dell'app (per-app language di Android 13) e, separata, lingua della scheda | HTTP |
| 20 | Wi-Fi: scansione, SSID, password, rete aperta (`nopass`), mostra password | `GET /api/scan`, `POST /api/config ssid, pass, nopass` | **Impostazioni → Wi-Fi** (+ provisioning §4.3) | HTTP |
| 21 | Reti salvate: elenco, attiva, dimentica (max 6) | `GET/POST /api/networks forget=…` | **Impostazioni → Wi-Fi → Reti salvate** | HTTP |
| 22 | Telefono BT: accoppia (finestra 2 min), dimentica | `POST /api/ble action=pair|forget`, `status.ble.*` | **Utente → Il mio telefono** (integrato nel flusso CDM) | HTTP |
| 23 | Telefono Wi-Fi: «questo è il mio telefono», dimentica | `POST /api/phone action=this|forget`, `status.wphone.*` | **Utente → Il mio telefono** | HTTP |
| 24 | Notifiche: prova (mail, messaggio, chiamata, fine), contatori, token nuovo/togli, esempio `curl` | `GET/POST /api/notify` | **Utente → Notifiche** (prove + selezione app + stato permesso + log); il token è gestito dall'app, l'esempio `curl` va in «Avanzate» | BLE / HTTP |
| 25 | Amici: vicini, presenta/dimentica, lato schermo sinistra/destra, codice di questo F1d0 | `GET/POST /api/friends add|remove|side` | **Impostazioni → Amici** | HTTP |
| 26 | Versione, progetto, IDF, data build, chip, flash, MAC, motivo del reset, heap, uptime, RSSI, IP, SSID, `rejoins` | `GET /api/version` | **Info** | HTTP |
| 27 | Rete (stato, IP, host `.local`, motivo disconnessione), meteo | `/api/status` `net.*`, `weather.*` | **Info** | HTTP |
| 28 | OTA da file (`f1d0.bin` o immagine completa) con barra di avanzamento | `POST /api/ota` `application/octet-stream` | **Info → Aggiornamento**: file scelto con SAF (`OpenDocument`), upload in streaming con progresso | HTTP |
| 29 | OTA da GitHub: controllo ultima release (dal telefono su `api.github.com`), download dalla scheda | `POST /api/ota tag=vX.Y.Z`, `GET /api/ota` (stato, progresso, `confirm_s`) | **Info → Aggiornamento** | HTTP (+ HTTPS GitHub dal telefono) |
| 30 | Conferma installazione con pressione lunga sul tasto entro 30 s, rollback | `GET /api/ota` `state`, `confirm_s` | **Info → Aggiornamento**: animazione «premi a lungo il tasto di <nome>» con conto alla rovescia | HTTP |
| 31 | Riavvio dopo cambio Wi-Fi (`restart:true`) | risposta di `/api/config` | messaggio + attesa di ricomparsa via mDNS | HTTP |
| 32 | Modalità setup (`net.state==2`) apre Impostazioni → Wi-Fi | `/api/status` | Provisioning (§4.3) | HTTP |
| 33 | Scorciatoia Home / manifest | `/manifest.json`, `/icon.svg` | non serve (l'app è installata) | — |

Nuove voci solo-app: **Utente → Cuccioli associati** (aggiungi, rinomina localmente, riordina, rimuovi), **Utente → Permessi** (stato di accesso notifiche, BT, batteria), **Utente → Privacy**.

## 8. Distribuzione e repository

| Tema | Proposta |
|---|---|
| Dove sta il codice | cartella **`android/`** nello stesso repo `fpellizz/f1d0` (un progetto Gradle autonomo, wrapper incluso); asset sorgente delle illustrazioni in `docs/app/art/` o `android/art-src/` |
| Build | Gradle Kotlin DSL + version catalog (`gradle/libs.versions.toml`), AGP recente; `./gradlew assembleRelease` |
| Versioning | stesso semver del firmware ma **tag separati** `app-vX.Y.Z` (il firmware usa `vX.Y.Z` e l'OTA costruisce l'URL da quel tag: non vanno confusi); `versionCode` derivato |
| Firma | keystore di rilascio **fuori dal repo** (es. `~/.config/f1d0/release.jks`), password da variabili d'ambiente; perdere la chiave = gli aggiornamenti non si installano sopra → backup |
| Rilascio | APK firmato come asset della release GitHub (`f1d0-app-vX.Y.Z.apk`), note con avviso «Consenti impostazioni con restrizioni» per l'accesso alle notifiche. Come per il firmware, `gh release create` lo lancia l'utente |
| Aggiornamenti | l'app controlla `api.github.com/repos/fpellizz/f1d0/releases` (filtrando i tag `app-v*`) e propone il download; nessun aggiornamento silenzioso |
| F-Droid | possibile solo con dipendenze FOSS → ZXing al posto di ML Kit (§2.1); da valutare più avanti |
| Play Store | richiede verifica sviluppatore, privacy policy e dichiarazione sull'uso di `NotificationListenerService` (revisione manuale): fuori scope per ora |
| CI (facoltativa) | GitHub Actions: lint + unit test + `assembleDebug` su ogni PR che tocca `android/`; firma solo in locale |
| Licenza | Apache 2.0 come il repo; licenza delle illustrazioni da dichiarare a parte |

## 9. Piano di lavoro

| Fase | Contenuto | Dipende da | Stima |
|---|---|---|---|
| 0 | Scheletro `android/`, tema, navigazione, `HttpTransport` + modelli JSON, aggiunta manuale per IP | — | 3–4 gg |
| 1 | Dashboard, Gioca/coccole, Stati d'animo, Animazioni (righe 1–10 della mappa) con illustrazioni segnaposto | 0 | 5–6 gg |
| 2 | Ricordi/diario (traduzioni), Impostazioni complete, Info (righe 11–27) | 1 | 5–7 gg |
| 3 | OTA file + GitHub con conferma (righe 28–31) | 2 | 3–4 gg |
| 4 | Pairing QR + CDM + bond + mDNS + provisioning Wi-Fi; firmware: QR `f1d0://pair`, `_f1d0._tcp` | 0, `protocollo-ble.md` | 6–8 gg (app) + firmware a parte |
| 5 | `BleTransport` (notify + stato rapido) secondo `protocollo-ble.md` | 4 | 4–6 gg |
| 6 | NotificationListener, classificatore, dispatcher multi-cucciolo, coda, onboarding permessi/restricted settings | 5 (o HTTP subito) | 5–7 gg |
| 7 | Illustrazioni definitive (132 immagini), rifinitura animazioni, accessibilità | parallela | TODO: confermare chi le produce e con che strumento |
| 8 | Test sul campo (2 schede, Pixel), firma, primo rilascio `app-v0.1.0` | tutte | 3 gg |

Totale app ≈ 34–45 giorni lavorativi (6–8 settimane-uomo), escluse le illustrazioni e il lato firmware. La fase 6 può partire su HTTP (già supportato da `/api/notify`) prima che il BLE sia pronto.

## 10. Rischi

| Rischio | Impatto | Mitigazione |
|---|---|---|
| Restricted settings per l'APK sideloaded | l'utente non riesce ad attivare l'accesso alle notifiche | guida passo-passo in app; verificare su Pixel con Android aggiornato |
| RAM della scheda con GATT + Wi-Fi + TLS (meteo/OTA) | crash/watchdog o heap a 13 KB come in `v0.16.1` | connessione GATT su richiesta e breve; niente OTA via BLE; misurare `heap_min` durante notifiche + meteo |
| CDM e RPA/indirizzo della scheda | presenza non rilevata, associazione che non trova il dispositivo | verificare l'indirizzo usato dal firmware; fallback a connessione diretta col device bonded |
| Classificazione delle chiamate dal dialer | chiamate perse o doppie | opzione `TelephonyCallback`; test con chiamate reali e VoIP |
| mDNS inaffidabile su alcune reti (es. Wi-Fi dell'ufficio che ha già «staccato» Luna) | dashboard offline | IP memorizzato + aggiornato da `/api/status`; inserimento manuale |
| HTTP in chiaro e API senza autenticazione (solo `X-F1d0` + token notifiche) | chiunque in LAN può comandare la scheda | invariato rispetto alla pagina; il segreto del QR può diventare un header di autenticazione per tutte le POST in un firmware futuro (TODO: confermare) |
| Peso e coerenza delle 132 illustrazioni | ritardi, APK grosso | segnaposto vettoriali finché non ci sono; caricamento per animale |
| Licenza delle illustrazioni | non pubblicabili nel repo Apache 2.0 | decidere fonte e licenza prima della fase 7 |
| Disallineamento app ↔ firmware | funzioni mancanti su schede vecchie | `capabilities` ricavate da `/api/version` (versione minima per funzione); UI che nasconde ciò che la scheda non supporta |

## 11. Piano di test

| Livello | Cosa | Come |
|---|---|---|
| Unit | parser JSON di `/api/status` ecc., parser QR (`f1d0://`, `WIFI:`, `http://`), classificatore notifiche, regole di dedupe/scadenza/retry, traduzione del diario | JUnit + Turbine; JSON reali catturati dalle schede (senza SSID/IP reali nei fixture del repo pubblico) |
| HTTP | tutti gli endpoint, errori 400/403, timeout, upload OTA con progresso | MockWebServer; più il **server Python finto** già usato per la pagina (CLAUDE.md §6), lanciato sull'host e raggiunto dall'emulatore su `10.0.2.2` |
| UI | navigazione, dashboard, stati vuoti/offline, font grandi, IT/EN | Compose UI test + screenshot test (Roborazzi o Paparazzi) su emulatore |
| BLE | `BleTransport`, coda GATT, riconnessioni | **l'emulatore non ha Bluetooth reale**: unit test con un `FakeGatt`; integrazione solo su **Pixel fisico** con Figaro/Luna; nRF Connect per ispezionare il GATT; in alternativa un periferico finto su un secondo telefono (nRF Connect «Advertiser/Server») per sviluppare prima che il firmware sia pronto |
| CDM | associazione, presenza in/fuori raggio, riavvio processo | Pixel fisico: allontanarsi/spegnere la scheda, `adb shell am kill`, verificare il risveglio del `CompanionDeviceService` |
| Notifiche | Gmail, Messages, WhatsApp, Telegram, chiamata GSM e VoIP, raffiche, Doze | Pixel fisico; Doze forzato con `adb shell dumpsys deviceidle force-idle`; notifiche di prova con un'app di test che pubblica notifiche con `category` diverse (funziona anche su emulatore per il solo classificatore + HTTP) |
| Restricted settings | installazione APK sideloaded, attivazione accesso notifiche | Pixel fisico, APK release installato da file |
| Multi-cucciolo | inoltro a Figaro e Luna, una spenta, una fuori Wi-Fi | due schede reali |
| OTA | file e GitHub, conferma col tasto, annullamento, rollback | schede reali, come nei test di `v0.9.0` |
| Firmware | `heap_min` durante notifiche BLE ripetute + meteo + pagina aperta | log seriale / `/api/version` |

## 12. Domande aperte

- TODO: confermare `applicationId` e nome visualizzato dell'app («F1d0»?).
- TODO: confermare formato del QR di associazione, gestione del segreto e quali azioni passano su BLE (dipende da `protocollo-ble.md`).
- TODO: confermare se le POST HTTP diverse da `/api/notify` debbano richiedere il segreto in un firmware futuro.
- TODO: confermare fonte, stile definitivo e licenza delle illustrazioni (`docs/app/art/`).
- TODO: confermare la schermata «Utente»: oggi l'app ha un solo proprietario e nessun account; proposta = telefono, notifiche, cuccioli associati, permessi, privacy.
