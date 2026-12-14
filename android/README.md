# F1d0 — Android app

Companion app for the F1d0 desk buddy: same functions as the board's web page, plus QR pairing,
Bluetooth and phone notifications. Design documents: `docs/app/architettura-android.md`,
`docs/app/ux.md`, `docs/app/protocollo-ble.md`, prototype `docs/app/mockup/index.html`.

Status: **0.1.0, first full version** — every screen of the web app, real HTTP and BLE transports,
QR pairing, phone notification forwarding and self-update from GitHub releases (`app-vX.Y.Z`).
Builds use the real services; build with `-Pf1d0.fake=true` to use the fake pets (Luna the cat, Figaro the dog).

## Build

| Tool | Version |
|---|---|
| Gradle (wrapper) | 9.9.4 |
| Android Gradle Plugin | 9.5.3 (built-in Kotlin) |
| Kotlin | 2.4.21 (Hilt 2.61 reads Kotlin metadata up to 2.4) |
| compileSdk / targetSdk / minSdk | 36 / 36 / 31 |
| JDK | **17, full JDK with `javac`** |

Requirements:

- Android SDK with `platforms;android-36` and build-tools 35+; write its path in
  `android/local.properties` (`sdk.dir=/path/to/Android/Sdk`, not committed).
- A JDK 17. `gradle/gradle-daemon-jvm.properties` asks Gradle to run on 17 and finds it among the
  local installations (SDKMAN, `/usr/lib/jvm`, `JAVA_HOME`…); toolchain auto-download is
  **disabled** (`gradle.properties`). A JRE without `javac` (e.g. a "headless" distro package) is
  not enough: Hilt and lint need the compiler.

```bash
cd android
./gradlew assembleDebug          # app/build/outputs/apk/debug/app-debug.apk  (id …f1d0.debug)
./gradlew assembleRelease        # app/build/outputs/apk/release/app-release.apk
./gradlew testDebugUnitTest lint
```

Library versions are pinned to the newest that still compile against android-36: Compose 1.12+,
core 1.19+, navigation 2.10+, OkHttp 5.5+ and Coil 3.6+ need compileSdk 37 (see the comment at
the top of `gradle/libs.versions.toml`).

### Version

`appVersion=X.Y.Z` in `gradle.properties` (or `-PappVersion=X.Y.Z`). `versionCode` is
`MAJOR*1_000_000 + MINOR*1_000 + PATCH`. App release tags are `app-vX.Y.Z`; `vX.Y.Z` belongs to
the firmware (the board's GitHub OTA builds its URL from that tag).

### Signing

The release key never enters the repo. `app/build.gradle.kts` reads
`~/.config/f1d0-android/keystore.properties` (override with `-Pf1d0.signing=/path`):

```properties
storeFile=/home/<you>/.config/f1d0-android/release.jks
storePassword=…
keyAlias=f1d0
keyPassword=…
```

If the file is missing the release APK is signed with the **debug** key and Gradle prints a
warning. Back up `release.jks` and its properties: losing them means users must uninstall to
update.

## Structure

Single `:app` module, packages instead of modules (one author, small app).

| Package | Content |
|---|---|
| `core` | **the contract**: `PetRepository`, `PairedPetStore`, `PetTransport` + `Capability` |
| `core.model` | domain models (`PetStatus`, `Mood`, `Scene`, `Animal`, `DiaryEntry`, `Friend`, `PetConfig`, `ConfigUpdate`, `OtaState`, …), `PetAction`, `F1d0Error` |
| `core.pairing` | `QrPayload`: parser of the three QR codes (`f1d0://p?…`, `WIFI:…`, `http://…/`) |
| `core.fake` | `FakePetRepository`, `FakePairedPetStore`, `FakeData` (previews, demos, tests) |
| `di` | Hilt bindings (`CoreModule`) |
| `ui.theme` | colours from the mockup, pet colour → `PetColors` (pet / deep / soft), Nunito, shapes |
| `ui.components` | `PetPortrait`, top bar with kebab menu, placeholder screen |
| `ui.navigation` | type-safe `Route`s and `F1d0NavHost` |
| `ui.<feature>` | `onboarding`, `dashboard`, `cuddle`, `moods`, `scenes`, `memories`, `settings`, `info`, `user` |

Stable ids shared with the firmware (`Animal.id`, `Mood.id`, `Scene.actionId`,
`NotifyType.id`) are the strings of `firmware/main/web.c`; BLE `protocolId`s follow
`protocollo-ble.md` §2.7 and still need confirming against the firmware.

### Illustrations

SVGs live in `app/src/main/assets/art/` (copied from `docs/app/art/`) and are drawn with Coil +
its SVG decoder. `PetPortrait(animal, mood)` picks `<animal>-<mood>.svg`, then the mood's
fallback (`wink` → `happy`, `suspicious` → `angry`), then `<animal>.svg`: new moods only need the
file. The launcher icon is a VectorDrawable converted from `docs/app/art/app-icon-*.svg`
(the monochrome layer ignores the SVG clip path).

## Licences

- Code: Apache 2.0, as the repository.
- Nunito font: SIL Open Font License 1.1 (`app/src/main/assets/licenses/nunito-OFL.txt`).
- Illustrations: TODO: confirm source and licence (`docs/app/art/`).
