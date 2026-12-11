<div align="center">

<img src="docs/img/logo-light.svg#gh-light-mode-only" alt="OUIJA!" width="484">
<img src="docs/img/logo-dark.svg#gh-dark-mode-only" alt="OUIJA!" width="484">

<br><br>

**Komunikator internetowy dla ZX Spectrum.**<br>
Lobby, status dostępności na żywo i prywatne czaty dzięki kartridżowi Spectranext.<br>
Peer-to-peer. Bez konta. Bez własnego serwera do utrzymania.

[English](README.md) · [Español](README.es.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · **Polski** · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

<sub>`1.0.0` &nbsp;·&nbsp; ZX Spectrum + Spectranext &nbsp;·&nbsp; GPL-2.0-only</sub>

<br>

<img src="docs/img/hero.gif" alt="Czat w OUIJA!: wiadomość zostaje wpisana, wysłana, potwierdzona i dostaje odpowiedź" width="768">

</div>

<br>

OUIJA! to komunikator, którego Spectrum nigdy nie miał: klimat listy kontaktów z końca lat dziewięćdziesiątych, w 48K. Wczytaj jeden plik taśmy i trafisz do lobby ze wszystkimi, którzy zrobili to samo. Zobacz, kto jest obecny, zaproś kogoś do czatu, prowadź naraz tuzin rozmów.

Kartridż [Spectranext](https://docs.spectranext.net) zapewnia Wi-Fi i TLS. Wszystko inne, od parsera HTTP po ostatni piksel, działa na Z80.

<div align="center">

[Przegląd](#przegląd) &nbsp;·&nbsp; [Szybki start](#szybki-start) &nbsp;·&nbsp; [Sterowanie](#sterowanie) &nbsp;·&nbsp; [Co nowego](#co-nowego) &nbsp;·&nbsp; [Jak to działa](#jak-to-działa) &nbsp;·&nbsp; [Kompilacja](#kompilacja-ze-źródeł) &nbsp;·&nbsp; [Podziękowania](#podziękowania)

</div>

## W skrócie

<table>
<tr>
<td width="33%" valign="top"><b>128 kontaktów</b><br>Jedno lobby, podzielone na grupy: zaproszenia, połączeni, ulubieni, wszyscy pozostali i zablokowani.</td>
<td width="33%" valign="top"><b>12 czatów naraz</b><br>Każdy zachowuje własny szkic, kursor i 128 linii historii.</td>
<td width="33%" valign="top"><b>Najpierw zgoda</b><br>Nikt nie otworzy z tobą czatu, dopóki nie naciśniesz Y.</td>
</tr>
<tr>
<td valign="top"><b>Dostępność</b><br>Dostępny, nieobecny lub zajęty, rozpoznawalny po kształcie, nie tylko po kolorze.</td>
<td valign="top"><b>4 motywy</b><br>Przełączane na żywo: zmieniają się tylko kolory.</td>
<td valign="top"><b>Nic do hostowania</b><br>Publiczna usługa MATCH od Spectranext znajduje ludzi. Wiadomości płyną bezpośrednio między dwoma komputerami.</td>
</tr>
</table>

## Przegląd

<table>
<tr>
<td width="528"><img src="docs/img/startup.gif" alt="Neonowe logo zapala się, migocząc, a potem karta powitalna przechodzi przez trzy kroki połączenia" width="512"></td>
<td valign="middle"><b>Włącz i dołącz</b><br><br>Logo zapala się, migocząc jak neon, podczas wczytywania programu. Potem trzy kroki i jesteś w środku: kartridż się identyfikuje, ustala swój adres publiczny i dołącza do lobby.<br><br>Nie trzeba się nigdzie rejestrować. Twoją tożsamością jest numer seryjny kartridża i nadana mu nazwa.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Lobby w ciągłym ruchu</b><br><br>Ludzie pojawiają się, zmieniają status i wychodzą, gdy czytasz lub piszesz. Niedostępni ulubieni zachowują ostatnią znaną nazwę wyświetlaną, nawet po wyłączeniu Spectrum i ponownym wczytaniu OUIJA!.<br><br>Zielony oznacza dostępny, półkole nieobecny, przekreślone koło zajęty, a puste kółko niedostępny. Kropka w rogu oznacza ulubionego, koperta nieprzeczytaną wiadomość, a krzyżyk zablokowany kontakt.</td>
<td width="528"><img src="docs/img/lobby.png" alt="Lista kontaktów przewinięta do grup lobby i zablokowanych" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/request.png" alt="Zaproszenie do czatu od Iris czekające na Y lub N" width="512"></td>
<td valign="middle"><b>Nikt nie pisze do ciebie bez zaproszenia</b><br><br>Nieznajomy nie może do ciebie napisać. Prosi o czat, jego nazwa wskakuje na górę listy z <code>!</code>, a ty odpowiadasz <kbd>Y</kbd> lub <kbd>N</kbd>.<br><br>Druga strona zawsze dowiaduje się, co się stało: zaproszenie przyjęte, odrzucone albo brak odpowiedzi po minucie.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Czaty, które pamiętają</b><br><br>Zostaw czat w połowie pisania, odpowiedz komuś innemu i wróć: szkic, kursor i czytana linia są tam, gdzie były.<br><br>Każda wiadomość pokazuje swój los. <code>∧</code> oznacza, że jest jeszcze w drodze, <code>&gt;</code>, że dotarła, a <code>!</code>, że się nie udała. Nieudana wiadomość wraca do edytora.</td>
<td width="528"><img src="docs/img/chat.png" alt="Otwarty czat z Felissą i szkic w edytorze" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/scroll.gif" alt="Przewijanie historii czatu w górę i w dół" width="512"></td>
<td valign="middle"><b>128 linii wstecz</b><br><br>Klawisze strzałek przewijają historię otwartego czatu. W trakcie przewijania cztery kropki na ramce pokazują, gdzie jesteś.<br><br><kbd>CAPS SHIFT</kbd>+<kbd>ENTER</kbd> wraca do najnowszej wiadomości.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Jeden klawisz do całej reszty</b><br><br><kbd>EDIT</kbd> otwiera menu w dolnej linii: twój status, wybrany kontakt, widok, motyw, ustawienia i pomoc.<br><br>Nie przeszkadza, dopóki go nie wywołasz.</td>
<td width="528"><img src="docs/img/menu.png" alt="Dolne menu otwarte w grupie USER, z widoczną akcją ADDFAV" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-settings.png" alt="CONFIG, karta ustawień" width="512"></td>
<td valign="middle"><b>Ustawienia</b><br><br>Strefa czasowa, motyw, status po starcie i filtr kontaktów obowiązują w trakcie sesji. <code>NAME</code> ustawia nazwę, którą widzi lobby. Aby pominąć animację startową, ustaw <code>LOGO</code> na <code>OFF</code> i wybierz <code>SAVE</code>.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Dźwięki</b><br><br>Krótkie sygnały z beepera przy łączeniu, przy zaproszeniach do czatu, gdy ulubiony kontakt staje się dostępny, i przy nowych wiadomościach. Wyłącz wszystkie naraz albo pojedynczo.</td>
<td width="528"><img src="docs/img/config-sounds.png" alt="CONFIG, karta dźwięków" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-friends.png" alt="CONFIG, karta zapisanych znajomych" width="512"></td>
<td valign="middle"><b>Znajomi i zablokowani</b><br><br>Do 32 każdego rodzaju, zapisani na kartridżu i zarządzani z jednego miejsca, nawet gdy nie ma ich w lobby.<br><br>Zablokowany kontakt pozostaje widoczny z krzyżykiem i nie może ani do ciebie pisać, ani prosić o czat.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Pomoc na pokładzie</b><br><br>Potrzebne klawisze są o jedno menu dalej, na samym komputerze.</td>
<td width="528"><img src="docs/img/help.png" alt="Panel HELP z listą głównych klawiszy" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/about.png" alt="Panel ABOUT z wersją, autorami, licencją i adresem repozytorium" width="512"></td>
<td valign="middle"><b>Informacje o programie</b><br><br>Wersja, autorzy, licencja i adres tego repozytorium.</td>
</tr>
</table>

### Motywy

<div align="center">

<img src="docs/img/themes.png" alt="Jeden ekran podzielony na cztery pasy, po jednym na motyw" width="768">

<sub>Jeden ekran, cztery palety: <b>SPCTNX</b>, <b>TERMNL</b>, <b>COMNDR</b> i <b>ALTOX</b>.</sub>

<br><br>

<img src="docs/img/themes.gif" alt="Ten sam czat przechodzący przez cztery motywy" width="512">

</div>

## Szybki start

**Potrzebujesz**

- ZX Spectrum 48K, 128K, +2 lub +3 z kartridżem Spectranext skonfigurowanym do twojej sieci Wi-Fi. Kartridż uruchamia każdy model w trybie 48K, a OUIJA! więcej nie potrzebuje.
- Firmware z tożsamością MATCH. Wersja referencyjna to `1.4-5217bab9`.
- Nic więcej: kartridż wczytuje OUIJA! z sieci. `OuijaZX.tap` jest też na stronie [najnowszego wydania](https://github.com/IgnacioMonge/ouija/releases/latest), możesz go również [skompilować](#kompilacja-ze-źródeł).

**Wczytywanie**

W menu Spectranext wybierz **Load Resource URL** i wpisz jeden z tych adresów:

- `https://ignaciomonge.github.io/ouija/` uruchamia OUIJA! prosto z sieci, bez instalowania czegokolwiek.
- `https://ignaciomonge.github.io/ouija/install/` instaluje OUIJA! w pamięci samego kartridża i uruchamia go. Potem uruchamiaj `OUIJA.ZX` z pamięci lokalnej. Aby zaktualizować, wczytaj adres ponownie.

W obu przypadkach znajomi, blokady, ustawienia i nazwa zostają na kartridżu. [Strona OUIJA!](https://ignaciomonge.github.io/ouija/) pokazuje te same kroki.

Aby zamiast tego skopiować TAP ręcznie, umieść `OuijaZX.tap` w pamięci samego kartridża. Dokumentacja Spectranext pokazuje, jak to zrobić przez webową przeglądarkę plików kartridża lub narzędzie `spx`: [synchronizacja z komputerem](https://docs.spectranext.net/development/syncing-with-computer). Potem na Spectrum:

```
%fs 0
%tapein "OuijaZX.tap"
LOAD ""
```

Możesz też wczytać plik z folderu na swoim komputerze. Potrzebny jest do tego działający na nim serwer TNFS, na przykład `tnfsd`; zobacz [konfiguracja montowania](https://docs.spectranext.net/tutorials/setting-up-mounts).

```
%mount 3,"tnfs://<ip-twojego-komputera>/"
%fs 3
%tapein "OuijaZX.tap"
LOAD ""
```

**Ustaw swoją nazwę w lobby**

Otwórz `CONFIG > SETTINGS > NAME` i naciśnij <kbd>ENTER</kbd>. Zmień nazwę (do 12 znaków) i naciśnij <kbd>ENTER</kbd>, aby zapisać, albo <kbd>BREAK</kbd>, aby anulować. OUIJA! ogłasza zmianę w lobby bez zrywania połączenia. Aby wrócić do nazwy kartridża, wyczyść pole i naciśnij <kbd>ENTER</kbd>.

Jeśli dwa kontakty mają tę samą nazwę, ich wiersze dostają różne oznaczenia, na przykład `ALEX·0A` i `ALEX·0B`. Kontakt o takiej samej nazwie jak twoja również dostaje oznaczenie. To samo oznaczenie towarzyszy kontaktowi w powiadomieniu o zaproszeniu i w tytule czatu.

**Przywitaj się**

1. Poczekaj na trzy kroki połączenia. Nagłówek zmienia się na `ONLINE`, a twoja nazwa pojawia się pod logo.
2. Przejdź do kontaktu za pomocą <kbd>CAPS SHIFT</kbd>+<kbd>6</kbd> / <kbd>7</kbd> i naciśnij <kbd>ENTER</kbd>. Za pierwszym razem wysyła to zaproszenie do czatu.
3. Gdy czat się otworzy, tytuł pokazuje obie nazwy, na przykład `IGNACIO & FELISSA`. Wpisz tekst i naciśnij <kbd>ENTER</kbd>.

**Jeśli nie startuje**

| Komunikat | Co zrobić |
|---|---|
| `No Spectranext. Press ENTER to retry` | Nie znaleziono kartridża. Sprawdź go i naciśnij <kbd>ENTER</kbd>. |
| `No free SRAM. Power off and reload` | OUIJA! potrzebuje 18 z 20 stron pamięci, które kartridż ma wolne po zimnym starcie. Ponowne wczytanie zwalnia strony poprzedniego wczytania, ale inny program może nadal zajmować część z nich. Wyłącz i włącz zasilanie, a potem wczytaj program przed czymkolwiek innym. |
| `Firmware has no MATCH identity` | Zaktualizuj firmware kartridża. |
| `Saved lists unreadable; retry ONLINE` | Znajomi, blokady, ustawienia i zapisane nazwy są przechowywane w pamięci XFS kartridża, w slocie 0 (`/OUIJAZX.FAV`, `/OUIJAZX.BLK`, `/OUIJAZX.CFG`, `/OUIJAZX.NAM`, `/OZFR00.NAM`..`/OZFR1F.NAM`). Sprawdź, czy slot 0 jest dostępny, albo wykonaj kopię zapasową i usuń uszkodzone pliki, a potem wybierz `STATUS` > `ONLINE`. |

## Sterowanie

Na 48K z gumowymi klawiszami <kbd>EDIT</kbd> to <kbd>CAPS SHIFT</kbd>+<kbd>1</kbd>, strzałki <kbd>←</kbd> <kbd>↓</kbd> <kbd>↑</kbd> <kbd>→</kbd> to <kbd>CAPS SHIFT</kbd>+<kbd>5</kbd> <kbd>6</kbd> <kbd>7</kbd> <kbd>8</kbd>, <kbd>BREAK</kbd> to <kbd>CAPS SHIFT</kbd>+<kbd>SPACE</kbd>, a <kbd>DELETE</kbd> to <kbd>CAPS SHIFT</kbd>+<kbd>0</kbd>. Poniżej <kbd>CS</kbd> oznacza <kbd>CAPS SHIFT</kbd>.

| Klawisz | Na liście kontaktów | W edytorze czatu |
|---|---|---|
| <kbd>EDIT</kbd> | Otwórz lub zamknij menu | Otwórz lub zamknij menu |
| <kbd>↑</kbd> <kbd>↓</kbd> | Przesuń zaznaczenie | Przewiń historię czatu |
| <kbd>←</kbd> <kbd>→</kbd> | Strona w górę lub w dół | Przesuń kursor w szkicu |
| <kbd>ENTER</kbd> | Otwórz czat albo wyślij zaproszenie do czatu | Wyślij wiadomość. Jeśli pole jest puste, przejdź do najnowszej wiadomości |
| <kbd>BREAK</kbd> | | Wróć do listy kontaktów |
| <kbd>DELETE</kbd> | | Usuń znak przed kursorem |
| <kbd>CS</kbd>+<kbd>ENTER</kbd> | | Przejdź do najnowszej wiadomości |
| <kbd>CS</kbd>+<kbd>2</kbd> | Przejdź do oczekującej prośby o czat, a jeśli jej nie ma, do ostatniego kontaktu z nieprzeczytanymi wiadomościami lub poprzedniego czatu | To samo |
| <kbd>Y</kbd> / <kbd>N</kbd> | Przyjmij lub odrzuć wybrane zaproszenie do czatu | |

Historię można też przewijać klawiszami <kbd>CS</kbd>+<kbd>3</kbd> / <kbd>4</kbd> lub <kbd>SYMBOL SHIFT</kbd>+<kbd>Q</kbd> / <kbd>W</kbd>, a <kbd>SYMBOL SHIFT</kbd>+<kbd>I</kbd> lub <kbd>E</kbd> wraca do najnowszej wiadomości.

### Menu

<kbd>EDIT</kbd> je otwiera. <kbd>←</kbd> <kbd>→</kbd> zmieniają grupę, <kbd>↑</kbd> <kbd>↓</kbd> przechodzą przez jej akcje, <kbd>ENTER</kbd> wykonuje tę widoczną na ekranie, a <kbd>EDIT</kbd> lub <kbd>BREAK</kbd> je zamyka.

| Grupa | Akcje |
|---|---|
| `STATUS` | `ONLINE` lub `DISCNT`, `AWAY`, `BUSY` |
| `USER` | `ADDFAV` lub `REMFAV`, `BLOCK` lub `UNBLCK`, `FORGET`, `CLOSE`. Działają na wybrany kontakt. |
| `VIEW` | `ALL`, `FAVS` |
| `THEME` | `SPCTNX`, `TERMNL`, `COMNDR`, `ALTOX` |
| `CONFIG` | Ustawienia, dźwięki, zapisani znajomi i zablokowane kontakty |
| `INFO` | `HELP`, `ABOUT` |

`CLOSE` zwalnia czat i usuwa jego historię oraz szkic. `FORGET` dodatkowo usuwa kontakt z twojej listy. `BLOCK` zostawia kontakt widoczny i zatrzymuje jego wiadomości oraz zaproszenia.

## Co nowego

Każde wydanie dostaje tu własny wpis. Pełna lista, w formacie [Keep a Changelog](https://keepachangelog.com/pl/1.1.0/), znajduje się w [dzienniku zmian](CHANGELOG.md) (po angielsku).

### 1.0.0 · 2026-12-11

Pierwsze opublikowane wydanie.

- **Lobby i dostępność.** Do 128 kontaktów, pogrupowanych i aktualizowanych na żywo. Dostępny, nieobecny i zajęty.
- **Zaproszenia do czatu.** Czat zaczyna się tylko wtedy, gdy obie strony się zgodzą. Zaproszenia czekają do minuty i zawsze dostają odpowiedź.
- **12 czatów po 128 linii.** Historia jest przechowywana w pamięci kartridża, a każdy czat przywraca swój szkic i miejsce czytania.
- **Znajomi i zablokowani** zapisani na kartridżu, po 32 każdego rodzaju.
- **Własna nazwa.** Do 12 znaków, ustawiana w CONFIG i ogłaszana w lobby. Tytuł czatu pokazuje obie nazwy.
- **Rozróżnianie identycznych nazw.** Kontakty o tej samej nazwie dostają oznaczenie, na przykład `ALEX·0A`.
- **CONFIG.** Strefa czasowa, status po starcie, filtr, motyw, dźwięki i opcjonalne logo startowe. Zapisz ustawienia, aby użyć ich przy następnym uruchomieniu.
- **Neonowy start.** Logo zapala się, migocząc, podczas wczytywania klienta.
- **Dźwięki.** Sygnały z beepera dla połączenia, zaproszeń, ulubionych i wiadomości.
- **Cztery motywy** przełączane na żywo.
- **Znacznik przewijania.** Cztery kropki na ramce czatu pokazują twoją pozycję, gdy historia się przesuwa.
- **Pomoc i informacje o programie** na samym komputerze.

## Jak to działa

```mermaid
flowchart LR
    A["ZX Spectrum<br/>Spectranext + OUIJA!"]
    B["ZX Spectrum<br/>Spectranext + OUIJA!"]
    M[("Spectranext MATCH<br/>usługa publiczna")]
    A -->|"HTTPS: lobby, dostępność, parowanie"| M
    B -->|"HTTPS"| M
    A <-->|"UDP: wiadomości, potwierdzenia, keep-alive"| B
```

Każdy komputer zgłasza się przez HTTPS do publicznej usługi MATCH od Spectranext i odczytuje, kto jeszcze jest obecny. Gdy ktoś wyśle prośbę o czat, MATCH od razu zwraca obu stronom publiczny adres IP i port UDP drugiej strony (ustalone przez STUN) — przed zgodą Y/N, a nawet jeśli proszący jest zablokowany — natomiast klient otwiera czat i przyjmuje wiadomości dopiero po naciśnięciu Y. Od tej chwili wiadomości idą bezpośrednio z jednego Spectrum do drugiego przez UDP, a odbiór każdej z nich jest potwierdzany.

Nie ma serwera OuijaZX. Dzięki temu wszystko jest proste, ale to też wyznacza ograniczenia:

- **Brak szyfrowania między stronami i brak zweryfikowanych tożsamości.** MATCH tylko kieruje ruchem; nie uwierzytelnia. Blokada zatrzymuje zwykłe prośby, ale nie kogoś, kto podrobi swój numer seryjny, a podszycie się pod ulubiony kontakt pozwala nadpisać jego zapamiętaną nazwę w XFS.
- **Wymagana jest bezpośrednia ścieżka UDP.** Nie ma serwera pośredniczącego (relay). Dwa komputery za tym samym routerem połączą się tylko wtedy, gdy router obsługuje UDP hairpinning.
- **Historia trwa tylko przez sesję.** Jest w pamięci RAM kartridża i znika po wyłączeniu lub resecie. Znajomi, blokady, ustawienia i zapisane nazwy pozostają w slocie 0 XFS.
- **Brak skrzynki offline.** Obie strony muszą być online.
- **Możesz wpisać 118 znaków** w dwóch liniach wprowadzania. Gdy się zapełnią, usuń znak, aby zrobić miejsce. Wiadomości przychodzące mogą mieć do 120 znaków. Wiadomości są wyświetlane wielkimi literami, a interfejs jest po angielsku.

## Kompilacja ze źródeł

Potrzebujesz Pythona 3.11, GNU make, [z88dk](https://github.com/z88dk/z88dk) w `PATH` i kopii roboczej [SDK SpectraNext](https://github.com/IgnacioMonge/SpectraNext) zawierającej commit `7b5440e` (SDK 0.15.0).

```sh
python tools/build.py --spectranext ../SpectraNext
```

Wynikiem jest `build/OuijaZX.tap`, ten sam plik dla kartridża i dla emulatora. `--name`, `--service`, `--stun`, `--stun-port` i `--utc-offset` pozwalają go dostosować.

[Przewodnik dla deweloperów](docs/desarrollo.md) (po hiszpańsku) opisuje załatany emulator FuseX, pętlę testową bez pisania na klawiaturze, testowych rozmówców i zestawy testów.

## Dokumentacja

| Dokument | Zawartość |
|---|---|
| [Dziennik zmian](CHANGELOG.md) | Co wnosi każda wersja, w formacie Keep a Changelog. Po angielsku. |
| [Przewodnik dla deweloperów](docs/desarrollo.md) | Kompilacja, emulator, pętla testowa i weryfikacja. Po hiszpańsku. |
| [Dossier produktu](specs/ouijazx.md) | Wymagania, decyzje, pomiary i pokrycie. Po hiszpańsku. |
| [Notatki o backendzie Spectranext](docs/spectranext-backend.md) | Co robi kartridż i które wywołania blokują. Po angielsku. |
| [Kod stron trzecich](THIRD_PARTY.md) | Pochodzenie i licencje ponownie wykorzystanych komponentów. Po hiszpańsku. |

## Podziękowania

OUIJA! opiera się na wcześniejszych pracach:

- **[SpecTalkZX](https://github.com/IgnacioMonge/spectalkzx)**: renderer ekranu, pasek powiadomień i obsługa klawiatury.
- **[Shatranj](https://github.com/IgnacioMonge/shatranj)**: silnik dolnego menu i selektor w lobby.
- **Bow Commander** autorstwa Shrek / MB Maniax: czcionka 64-kolumnowa.
- **Ikkle-4** autorstwa Jacka Oatleya: 4-pikselowa czcionka menu i powiadomień.
- **ZX0** autorstwa Einara Saukasa: kompresja ramki ekranu i nakładek kodu (overlayów).
- **Spectranext**: kartridż, jego firmware i SDK oraz publiczna usługa MATCH.
- **[FuseX](https://github.com/speccytools/fusex)**: emulator używany do testów.

Rewizje, licencje i to, co zostało zaadaptowane, opisano w [THIRD_PARTY.md](THIRD_PARTY.md).

## Licencja

Copyright © 2026 M. Ignacio Monge García.

OUIJA! jest wolnym oprogramowaniem na licencji [GNU General Public License, wersja 2](LICENSE) (GPL-2.0-only).

<div align="center">
<br>
<sub>OUIJA! to nazwa na banerze. OuijaZX to nazwa robocza, używana przez pliki binarne i pozostałe pliki.</sub>
</div>
