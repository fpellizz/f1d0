# F1d0 — app Android: proposta UX/UI

| | |
|---|---|
| **Data** | 2026-12-14 |
| **Autore** | Fabio Pellizzaro (con Claude Code) |
| **Stato** | Proposta da rivedere — nessuna implementazione |
| **Prototipo** | [`mockup/index.html`](mockup/index.html) (cliccabile, 390×844, nessuna risorsa esterna) |
| **Illustrazioni** | [`art/`](art/) (12 animali + 6 umori del gatto) |

Obiettivo: un'app compagna di F1d0 con **le stesse funzioni della pagina web**, ma pensata per il massimo dell'usabilità: una dashboard con il ritratto del cucciolo e il suo stato, tre pulsanti grandi (Gioca e coccole, Stati d'animo, Animazioni) e un menu kebab in alto a destra (Impostazioni, Info, Utente). Associazione via QR.

---

## 1. Concept visivo — «il cuscino»

F1d0 è un peluche che vive in una scheda: l'app deve sembrare **morbida da toccare**. Un solo elemento memorabile — il **ritratto su un cuscino cucito** — e tutto il resto tranquillo.

| Elemento | Scelta | Perché |
|---|---|---|
| **Motivo** | Il ritratto sta su un «cuscino» con forma leggermente irregolare (raggi diversi per angolo) e una **cucitura tratteggiata** interna, come la cucitura di un peluche | È l'unico gesto decorativo; dice «giocattolo morbido» senza emoji |
| **Sfondo** | `#FFF1F6` latte di fragola | Caldo ma non il solito crema; fa risaltare il colore del cucciolo |
| **Inchiostro** | `#34214A` prugna (testo), `#6E5A84` (testo secondario) | Niente nero: più dolce, contrasto AAA su sfondo |
| **Colore del cucciolo** | `--pet` = colore scelto in Impostazioni (default viola `#B15CFF`), con `--pet-deep` (testo/pulsanti, scurito per contrasto ≥ 4,5:1 col bianco) e `--pet-soft` (fondi) | L'app **prende il colore del cucciolo**: Luna viola, Figaro arancione. Cambiare F1d0 ricolora l'app |
| **Bisogni** | Energia menta `#1FA67A`, Affetto rosa `#E8436A`, Divertimento giallo `#F5B800` | Tre colori stabili, riconoscibili anche con un'occhiata |
| **Barre** | «Gelatina»: pillole spesse 16 dp con un riflesso chiaro; si riempiono con un piccolo rimbalzo | Più tattili delle linear progress Material standard |
| **Tipografia** | Una sola famiglia arrotondata: **Nunito** (OFL, inclusa nell'APK, niente download); pesi 700 testo, 800 etichette, 900 titoli. Nome del cucciolo 36 sp/900 | Il nome è il titolo vero della schermata; le rotondità della font richiamano le forme del cuscino |
| **Forme** | Raggi grandi (22–30 dp) sulle card, raggio «irregolare» solo sui cuscini (ritratto, pulsante Accarezza, 3 pulsanti grandi) | La gerarchia si legge anche dalla forma: irregolare = cosa del cucciolo, regolare = impostazione |
| **Icone** | Icone a tratto arrotondato (2,2 dp) disegnate apposta, nessuna emoji; illustrazioni a colori solo nei tre pulsanti grandi | Richiesta esplicita: niente emoji per il cucciolo |
| **Ritratti** | Illustrazioni kawaii in `art/` (cartone/anime), una per umore del gatto | «Foto stile cartone» al posto delle emoji |

### Micro-animazioni (solo in risposta a un gesto, salvo una)
- **Respiro**: il ritratto sale e scende di 3 dp ogni 4,5 s — l'unico movimento spontaneo, fa sembrare il cucciolo vivo.
- **Squish** al tocco del ritratto o dopo un'azione (scala 1,08 × 0,92 e ritorno).
- **Cuori** che salgono dal pulsante Accarezza.
- Le barre dei bisogni si riempiono con un rimbalzo quando cambiano.
- Schermate: scorrimento orizzontale (push/pop); menu kebab che si apre dall'angolo; bottom sheet per cambiare cucciolo.
- Con «Rimuovi animazioni» di Android attivo: tutto statico.

---

## 2. Architettura dell'informazione

```
Primo avvio: Benvenuto → Scansiona QR → Trovato «Luna» → Permessi → Fatto
                                                                    │
Dashboard ──────────────────────────────────────────────────────────┘
 ├─ [selettore cucciolo ▾]  → bottom sheet: Luna · Figaro · Aggiungi un F1d0
 ├─ ritratto (tocco = carezza) · nome · età · umore · presenza
 ├─ barre: energia, affetto, divertimento
 ├─ ultima riga del diario  → Ricordi
 ├─ [Gioca e coccole]  [Stati d'animo]  [Animazioni]
 └─ ⋮ kebab: Impostazioni · Ricordi · Info · Utente
```

Niente bottom navigation: la dashboard è il centro e tutto è a **un tocco** da lì (al massimo due per le sotto-pagine di Impostazioni). Il tasto Indietro di Android torna sempre alla dashboard.

**Ricordi** non era tra i tre pulsanti richiesti: lo raggiungi toccando la riga del diario sulla dashboard **e** dal kebab. *Da confermare.*

### Cosa sta dove: F1d0 contro telefono
| Sezione | Contiene | Regola |
|---|---|---|
| **Impostazioni** | proprietà **del F1d0 selezionato** (nome, animale, colore, display, LED, notte, luogo, lingua del display, reti Wi-Fi, amici) | si salva sulla scheda |
| **Utente** *(proposta)* | proprietà **di questo telefono e di chi lo usa** (nome del proprietario, presenza BT/Wi-Fi, avvisi delle notifiche, elenco dei F1d0 associati) | si salva nell'app; vale per tutti i F1d0 |
| **Info** | versione, aggiornamento, rete, sistema, meteo del F1d0 selezionato | sola lettura + OTA |

**Le notifiche stanno in Utente**: sono le app di *questo* telefono a generarle e l'accesso alle notifiche è un permesso del telefono. Un secondo telefono in casa avrà le sue scelte; un F1d0 non sa cosa sia WhatsApp. In Utente si sceglie anche *quali* F1d0 avvisare.

---

## 3. Schermate

### 3.1 Primo avvio (onboarding)
| Passo | Contenuto | Azioni |
|---|---|---|
| **Benvenuto** | Parata di animali illustrati, «Ciao! Qui vive il tuo F1d0.» | Inizia |
| **Scansiona QR** | Mirino con fotocamera; spiegazione: «tieni premuto il tasto 10 s, compare il QR; appena uscito dalla scatola gira da solo» | lettura automatica · «Non riesco a inquadrarlo» → inserisci indirizzo (`luna.local` o IP) |
| **Trovato** | Ritratto «sorpreso» del cucciolo letto da `/api/status`, nome, animale, età. «Premi a lungo il tasto sulla scheda per confermare» | Associa |
| **Permessi** | Due card: *Dispositivi nelle vicinanze* (presenza BT, amici) e *Accesso alle notifiche*, ognuna con il perché in una frase | Consenti (singolo) · Avanti (anche senza) |

**Ordine reale** (vedi il flusso di associazione qui sotto): «Dispositivi nelle vicinanze» si chiede **subito dopo la scansione e prima di associare**, perché `pair()` ne ha bisogno. L'accesso alle notifiche resta dopo l'associazione. Il prototipo mostra ancora le due card insieme.
| **Fatto** | Ritratto con occhi a cuore; sulla scheda parte l'arcobaleno | Vai da Luna |

**Due casi di QR** (la scheda ne mostra già due):
1. **QR della pagina** (`http://<ip>/`) — F1d0 già sul Wi-Fi: l'app ricava l'host e chiede conferma col tasto.
2. **QR del Wi-Fi di setup** (`WIFI:T:WPA;S:F1d0-XXXX;P:…;;`) — F1d0 nuovo: l'app si collega all'AP (`WifiNetworkSpecifier`), mostra l'elenco reti di `/api/scan`, invia SSID+password, attende il riavvio e ritrova il F1d0 via mDNS. Sostituisce il giro «telefono sull'AP + browser».

**Flusso di associazione Bluetooth** (allineato al contratto `PairingStep` di `core/PairingManager.kt`, 2026-12-14). Prima di `pair()` la schermata Permessi deve aver ottenuto `BLUETOOTH_CONNECT` e il Bluetooth deve essere acceso: se manca, la UI lo chiede subito, senza aspettare l'errore.

| Passo (`PairingStep`) | Cosa mostra l'app |
|---|---|
| `ApproveCompanion` | dialogo di sistema «Consenti a F1d0 di gestire Luna?»; l'app lo apre e mostra dietro il ritratto di Luna |
| `Connecting` | ritratto che «respira» + «Mi collego a Luna…» |
| `ConfirmCode(code)` | il codice in grande (cifre da 32 sp) e tre passi numerati, perché qui l'ordine conta: **1.** controlla che sul display di Luna ci sia lo stesso codice · **2.** tocca «Abbina» nel dialogo di Android · **3.** premi il tasto di Luna. Pulsante secondario «Il codice è diverso» → `confirmCode(false)` |
| `WaitingBoardButton` | illustrazione della scheda con il tasto evidenziato e «Premi il tasto di Luna» |
| `Authorizing` | «Quasi fatto…» (breve, nessuna azione) |
| `Done` | passa a Permessi notifiche / Fatto |
| `Failed(PERMISSION_DENIED)` | «Serve il permesso Dispositivi nelle vicinanze» + Apri impostazioni |
| `Failed(BLUETOOTH_OFF)` | «Accendi il Bluetooth» + pulsante che apre la richiesta di sistema |
| `Failed(altro)` | che cosa è andato storto e «Riprova»; mai un errore generico |

Con il **QR della pagina** il flusso è solo `Connecting → Done`: niente codice né tasto.

Nota: Android mostra sempre il **suo** dialogo «Abbina?» con il codice; l'app non può confermarlo da sola, quindi la schermata deve spiegarlo invece di nasconderlo. Il prototipo semplifica questo passaggio in un'unica schermata «Trovato Luna».

**Proposta firmware originale** (in parte superata dal flusso sopra): conferma con **pressione lunga del tasto** (stesso schema già usato per l'OTA) che rilascia all'app un **token** da mettere nelle POST. Oggi le POST richiedono solo `X-F1d0: 1`: chiunque sulla rete di casa può comandare F1d0; l'associazione darebbe un senso alla parola. Facoltativo: QR dedicato `f1d0://pair?host=…&id=<pet_id>`.

### 3.2 Dashboard
- **Barra in alto**: selettore cucciolo (mini-ritratto + nome + ▾) a sinistra; kebab a destra.
- **Ritratto** sul cuscino cucito: illustrazione dell'animale scelto; per il gatto, la variante dell'umore corrente (`cat-happy`, `cat-sleepy`…). Tocco = carezza.
- Nome (grande), «Gatta giovane · insieme da 12 giorni».
- Chip **umore** e chip **presenza** («Ti vede · Wi-Fi e Bluetooth» / «Non raggiungibile»).
- Tre **barre** con valore numerico.
- **Ultima riga del diario** con ora → Ricordi.
- Tre pulsanti grandi: **Gioca e coccole** (largo, colore pieno del cucciolo: è l'azione più frequente), **Stati d'animo**, **Animazioni**.
- Aggiornamento: polling di `/api/status` ogni 5 s mentre l'app è in primo piano; pull-to-refresh.

### 3.3 Gioca e coccole
- Ritratto piccolo + **fumetto** con la reazione («Purr… ancora!»).
- **Accarezza**: pulsante enorme rosa (= tasto breve: occhi a cuore + arcobaleno).
- Riquadri: **Gioca** (= doppio clic), **Sorpresa** (= triplo clic, scena a caso), **Palla a <amico>** (solo se un amico è vicino; altrimenti disattivato con spiegazione), **Scheda** sul display, **Ora e meteo** sul display, **QR code** sul display.

### 3.4 Stati d'animo
- Griglia 3×3 con i 9 umori illustrati: Tranquilla, Felice, Innamorata, Sorpresa, Assonnata, Triste, Arrabbiata, Occhiolino, Sospettosa (le etichette seguono il genere del cucciolo).
- **Durata**: 10 secondi · 1 minuto · Fino ad Auto (segmented, ricorda l'ultima scelta).
- **Auto: decide Luna**.
- *Mancano le illustrazioni* `cat-wink` e `cat-suspicious` (oggi riuso `cat-happy`/`cat-angry`), e le varianti d'umore degli altri 11 animali.

### 3.5 Animazioni
- **Sorprendimi** in cima (scena a caso, mai la stessa due volte).
- Scene raggruppate per «tono», ognuna con la sua icona:

| Gruppo | Scene |
|---|---|
| Sonnolenza | Sbadiglio, Stiracchiata, Ciondola dal sonno |
| Buffe | Starnuto, Singhiozzo, Puzzetta, Vertigine, Rotola, Brivido |
| Tranquille | Guarda in giro, Legge un libro, Beve, Bolla di sapone, Moscerino, Occhiata al tasto |
| Per fare festa | Coriandoli, Cucù |

- Nota in cima: partono solo se è sveglio e con l'umore su Auto. Se dorme: toast «Sta dormendo».

### 3.6 Ricordi (da diario della dashboard o dal kebab)
- 6 contatori: giorni insieme, carezze, partite, puzzette, ritorni, assenza record.
- **Carattere**: 4 cursori fissi (Tranquilla↔Vivace, Indipendente↔Affettuosa, Mattiniera↔Dormigliona, Pigra↔Curiosa), «sorteggiato alla nascita».
- **Diario**: 24 voci, i traguardi evidenziati nel colore del cucciolo.

### 3.7 Impostazioni (del F1d0 selezionato)
- **Il cucciolo**: nome (vincoli: ASCII, max 23, mostra l'indirizzo `luna.local` che ne deriva), animale (griglia 4×3 illustrata), colore (10 pallini + personalizzato; i colori scuri vengono schiariti come in firmware).
- **Display e LED**: luminosità, ora e meteo ogni minuto, LED, LED che respira di notte.
- **Notte** → sotto-pagina con due time picker (stessa ora = disattivata).
- **Luogo e fuso** → sotto-pagina: ricerca città (Open-Meteo geocoding dal telefono), nome mostrato, lat/lon, fuso con preset + stringa POSIX in «Avanzate».
- **Lingua** → app (segue il telefono, o IT/EN) e lingua del display.
- **Reti Wi-Fi** → sotto-pagina: reti salvate (in uso, dimentica — non quella in uso), cerca reti, aggiungi/cambia rete, nota «solo 2,4 GHz», «le password restano cifrate sul F1d0».
- **Amici**: elenco (nome, vicino/lontano, sentito X fa), **lato dello schermo** sinistra/destra (due pulsanti con freccia), Presenta / Dimentica, codice di questo F1d0, Aggiorna.

### 3.8 Info
- **Aggiornamento**: versione installata, ultima su GitHub (controllata dal telefono), «Aggiorna da GitHub» / «Da file»; spiegazione della conferma con pressione lunga entro 30 s e del rollback; avanzamento in percentuale.
- **Meteo**, **Rete** (rete, segnale, nome `.local`, IP, MAC, ricollegamenti), **Sistema** (acceso da, memoria, data build, IDF), versione dell'app.

### 3.9 Utente *(proposta)*
- **Come ti chiami** (per il diario: «Bentornato, Fabio!» — richiede firmware).
- **Questo telefono**: presenza via Bluetooth (accoppiamento gestito dall'app, niente più nRF Connect) e via Wi-Fi di casa («Questo è il mio telefono» automatico).
- **Avvisi sul display**: interruttori per Gmail, Messaggi, WhatsApp, Telegram, Chiamate; ore di silenzio; quali F1d0 avvisare; prova mail/chiamata. Il token di `/api/notify` lo gestisce l'app (Nuovo/Togli token in «Avanzate»).
- **I tuoi F1d0**: elenco associati, Aggiungi (→ scansione QR), Dissocia.

---

## 4. Stati: vuoto, errore, offline

| Situazione | Cosa si vede | Azione |
|---|---|---|
| F1d0 non raggiungibile | Banner giallo «Figaro non risponde da 2 h. È acceso e sul Wi-Fi?»; ritratto e barre desaturati con gli ultimi valori noti; azioni disattivate | Riprova |
| Telefono fuori casa | Banner «Sei fuori casa: Luna si vede solo sul Wi-Fi di casa» (l'API è locale) | — |
| Sta dormendo / notte | Chip umore «Dorme»; le scene rispondono «Sta dormendo»; carezza consentita (sveglia 1 min, come il tasto) | — |
| Umore forzato | Le scene avvisano «Prima rimetti l'umore su Auto» con pulsante diretto | Auto |
| Nessun amico vicino | Ritratto triste + «Nessun F1d0 qui intorno. Gli amici devono essere accesi e sul Wi-Fi.»; «Palla» disattivata | Cerca di nuovo |
| Nessun F1d0 associato | Si riparte dall'onboarding | Scansiona QR |
| QR non valido | «Questo QR non è di un F1d0. Sulla scheda tieni premuto il tasto 10 s.» | Riprova / indirizzo a mano |
| Errore di salvataggio | Toast con cosa non è stato salvato e perché («Nome: solo lettere senza accenti») | — |
| OTA in corso | Schermata bloccante con avanzamento e «Ora premi a lungo il tasto su Luna (30 s)» | Annulla |

Nel prototipo: pannello a sinistra → «F1d0 non raggiungibile», «Nessun amico vicino», oppure seleziona Figaro.

---

## 5. Accessibilità

- **Contrasto**: testo `#34214A` su `#FFF1F6` ≈ 13:1; testo bianco su `--pet-deep` ≥ 4,5:1. Per i colori personalizzati l'app calcola `--pet-deep` scurendo finché il contrasto col bianco è ≥ 4,5:1.
- **Target**: tutti i controlli ≥ 48 dp (icone 48, pulsanti 48–120, pallini colore 48, interruttori in righe da 64).
- **TalkBack**: ritratto = «Luna, gatta, felice. Tocca due volte per accarezzare»; barre = `ProgressBar` con valore («Energia 72 su 100»); pulsanti scena con etichetta testuale; i pallini colore hanno il nome («viola»); toast annunciati (`liveRegion polite`); selettore lato amico = «Figaro sta a destra».
- **Non solo colore**: i bisogni hanno icona + nome + numero; lo stato selezionato ha bordo spesso, non solo tinta.
- **Testo grande**: layout testato fino a 200 % (le griglie 3 colonne passano a 2).
- **Movimento ridotto** rispettato; nessun lampeggio.

## 6. Lingue IT/EN

- Lingua dell'app = lingua del telefono (IT, altrimenti EN), sovrascrivibile in Impostazioni → Lingua.
- Le stringhe del firmware (diario, carattere, meteo, errori) arrivano in italiano: l'app riusa la tabella di traduzione della pagina web (`T` + regex del diario).
- Etichette degli umori al genere del cucciolo in italiano (*Felice / Sorpresa-o / Innamorata-o*) — serve un campo «maschio/femmina/neutro». *Da confermare.*
- Evitare stringhe con parti concatenate: usare segnaposto (`{0} è un nuovo amico!`).

---

## 7. Mappa: funzione della pagina web → schermata dell'app

| Pagina web (scheda · sezione) | Funzione | Schermata app |
|---|---|---|
| Cucciolo · Come sta | icona animale, umore, bisogni, insieme da | Dashboard |
| Cucciolo · Coccole | Accarezza | Gioca e coccole (+ tocco sul ritratto) |
| Cucciolo · Coccole | Gioca | Gioca e coccole |
| Cucciolo · Coccole | Sorpresa (`random`) | Gioca e coccole + Animazioni («Sorprendimi») |
| Cucciolo · Scene | sbadiglio, stiracchiata, guarda in giro, moscerino, ciondola, vertigine, starnuto, rotola, legge, puzzetta, coriandoli, singhiozzo, brivido, beve, cucù, bolla, occhiata al tasto | Animazioni |
| Cucciolo · Sul display | Scheda, QR code, Ora e meteo | Gioca e coccole |
| Cucciolo · Umore | 9 umori, durata 10 s / 1 min / fino ad auto, Auto | Stati d'animo |
| Ricordi | contatori, carattere, diario | Ricordi |
| Impostazioni · Il cucciolo | nome, animale, colore (10 + personalizzato) | Impostazioni → Il cucciolo |
| Impostazioni · Display e LED | luminosità, info automatica, LED, LED di notte | Impostazioni |
| Impostazioni · Notte | dalle/alle | Impostazioni → Notte |
| Impostazioni · Luogo e fuso | cerca città, nome, lat/lon, preset fuso, POSIX TZ | Impostazioni → Luogo e fuso |
| Impostazioni · Lingua | lingua pagina, lingua del display | Impostazioni → Lingua |
| Impostazioni · Telefono | Accoppia BT, Dimentica, «Questo è il mio telefono», dimentica Wi-Fi | Utente → Questo telefono |
| Impostazioni · Amici | elenco, Presenta, Dimentica, lato sinistra/destra, Palla, codice | Impostazioni → Amici (Palla anche in Gioca e coccole) |
| Impostazioni · Notifiche | prova mail/messaggio/chiamata/fine, contatori, token | Utente → Avvisi sul display |
| Impostazioni · Rete Wi-Fi | reti salvate, dimentica, cerca, aggiungi, password | Impostazioni → Reti Wi-Fi (setup iniziale nell'onboarding) |
| Info · Versione | versione, build, IDF, ricollegamenti | Info |
| Info · Aggiornamento | OTA da file / da GitHub | Info → Aggiornamento |
| Info · Rete, Sistema, Meteo | IP, MAC, segnale, uptime, memoria, meteo | Info |
| `/manifest.json`, «Aggiungi a Home» | scorciatoia | sostituita dall'app |

Funzioni **nuove** che solo l'app può dare: inoltro delle notifiche senza Tasker (NotificationListenerService), accoppiamento BT guidato, setup Wi-Fi dal QR, più F1d0 in una sola app, (futuro) notifiche push locali «Luna si annoia».

---

## 8. Domande aperte

1. **Ritratto e colore**: le illustrazioni hanno colori naturali (gatto arancione) mentre il cucciolo è viola. Teniamo i colori naturali (e il colore resta solo nell'interfaccia e sulla scheda) o tingiamo le illustrazioni?
2. **Ricordi** fuori dai tre pulsanti: va bene raggiungerlo dal diario + kebab?
3. **Utente**: confermare il contenuto proposto, in particolare il «nome del proprietario» (richiede firmware).
4. **Associazione sicura con token** (conferma col tasto): la vogliamo? Cambia il firmware (`web.c`).
5. **Genere** del cucciolo per le etichette italiane.
6. Illustrazioni mancanti: `cat-wink`, `cat-suspicious` e gli umori degli altri animali.
7. Fuori casa l'app non vede F1d0 (API solo in LAN): accettabile per ora?
