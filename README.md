# Pulse

Naš cilj je, da Pulse postane **najhitrejši brskalnik za vsakdanjo rabo**. Zato vanj vključujemo le funkcije, ki jih pri brskanju res potrebuješ.

Različica za Windows x64 uporablja Blood, C++ in Microsoft Edge WebView2 ter ima vgrajen AdBlock. Za Linux glej [navodila za gradnjo in testiranje](Pulse/README.md#build-and-test).

Na novem zavihku pod logotipom vidiš različico Pulse in ločeno različico prevajalnika Blood. Pulse uporablja obliko **YYMMDD+N**. Na primer, `261230+2` pomeni drugo gradnjo 30. decembra 2026.

## Namestitev in posodobitev v Windows

V Windows 10 ali 11 (x64) odpri PowerShell in zaženi en ukaz. Za posodobitev zapri Pulse in ponovi isti ukaz.

```powershell
irm https://raw.githubusercontent.com/dejancencelj/blood_mmc_browser/main/install.ps1 | iex
```

V meniju **Start** poišči **Pulse Browser**. Skrbniških pravic ne potrebuješ. Ukaz prenese in zažene [namestitveno skripto](install.ps1), ki preveri SHA-256 paketa in namesti najnovejšo izdajo v `%LOCALAPPDATA%\Programs\Pulse`. Posodobitev ohrani profil, zaznamke in gesla.

Za ročno namestitev prenesi [Pulse-windows-x64.zip](https://github.com/dejancencelj/blood_mmc_browser/releases/latest/download/Pulse-windows-x64.zip), ga razširi in odpri `Pulse.exe`. Če se strani ne naložijo zaradi manjkajočega WebView2, namesti [Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/).

## Osnovne funkcije

Odpri nov zavihek z **+** ali **Ctrl+T**. V razdelku **Games** klikni [Grand šverc avto LJ](https://grandsverc.com/). Igra se odpre v istem zavihku. Slika je vgrajena v Pulse, zato se brskalnik s spletno stranjo igre poveže šele ob izbiri. Če si nastavil drugo domačo stran, za prikaz iger izprazni polje za domačo stran v **Settings**.

**Manjša obremenitev GPU-ja v igri Grand šverc** je privzeto vključena. Pulse za igro zmanjša širino in višino 3D-izrisa na 80 %. Pri površini 1440 × 810 tako igra izriše 1152 × 648 oziroma 36 % manj slikovnih pik na sličico. Slika je lahko nekoliko mehkejša. Izboljšanje hitrosti je odvisno od tega, kaj omejuje izris.

Za polno ločljivost odpri **··· → Settings** (Ctrl+,), odstrani kljukico pri **Reduce GPU load in Grand šverc**, klikni **Save** in ponovno naloži igro s **F5**. Nastavitev vpliva samo na igro na `https://grandsverc.com/` in njeno različico z `www`. WebGL ostane na voljo tudi pri polni ločljivosti.

| Bližnjica | Dejanje |
| --- | --- |
| Ctrl+T | Odpri nov zavihek. Enako naredi gumb **+** v vrstici zavihkov. |
| Ctrl+D | Dodaj ali odstrani zaznamek za prikazano stran. Enako naredi zvezdica. |
| Ctrl+Shift+T | Znova odpri zadnji zaprti zavihek v tem oknu. |
| Ctrl+J | Prikaži prenose, spremljaj napredek, prekliči prenos ali odpri datoteko. |
| Ctrl+Shift+E | Prikaži omrežne zahteve strani, status HTTP, velikost in čas nalaganja. |
| Ctrl+F | Poišči in označi besedilo na strani. Enter in Shift+Enter izbereta naslednji ali prejšnji zadetek. |
| Ctrl+Shift+N | Odpri zasebno okno. |
| Ctrl+Shift+Delete | Po potrditvi izbriši piškotke in predpomnilnik trenutnega profila. |
| Ctrl+F5 | Izbriši predpomnilnik HTTP trenutnega profila in znova naloži stran. Piškotki ostanejo. |
| F5 ali Ctrl+R | Običajno osveži stran. |
| Ctrl+, | Nastavi položaj zavihkov, iskalnik, domačo stran, mapo za prenose in obnovitev seje. |
| Alt+Home | Odpri domačo stran. |

V zgornji orodni vrstici klikni črto aktivnosti za **Network** ali puščico v pladenj za **Downloads**. Ob prehodu z miško se prikažeta ime in bližnjica.

Okno **Network** sledi aktivnemu zavihku in se osveži vsako sekundo. Prikaže dokument in do 250 virov, za katere stran hrani meritve. Velikost zajema telo odgovora brez glav, pri stisnjeni vsebini pa velikost pred razširitvijo. Pomišljaj pomeni, da podatek ni na voljo. Parametri za `?` in del za `#` so skriti. Pulse seznama ne shranjuje.

Za **zavihke na levi** odpri **··· → Settings**, označi **Show tabs in the left sidebar** in klikni **Save**. Položaj se spremeni takoj in ostane izbran tudi po ponovnem zagonu. Če želiš zavihke spet zgoraj, odstrani kljukico in shrani.

Klik na zaznamek v vrstici odpre stran. Dodatne zaznamke najdeš pod **»**. Meni **···** vsebuje tudi nastavitve. Za domačo stran vnesi celoten naslov HTTP ali HTTPS. Odpre se v novih zavihkih in ob zagonu brez shranjenih strani. Prazno polje ohrani začetni zaslon Pulse. Za prenose vnesi polno pot do obstoječe mape ali pusti polje prazno za sistemsko mapo.

Ob običajnem zaprtju okna Pulse privzeto shrani naslove odprtih spletnih strani in izbrani zavihek. Ob naslednjem zagonu naloži izbrano stran, ostale pa ob izbiri zavihka. Zaprtje zadnjega zavihka s Ctrl+W izprazni sejo. V nastavitvah lahko izklopiš **Restore open tabs at startup**, kar izbriše shranjeno sejo. Obnovitev ne vključuje obrazcev, neoddanih vnosov ali položaja na strani.

Zaznamki, nastavitve in naslovi seje so lokalno shranjeni brez šifriranja v `Pulse-Browser.db` v mapi profila. Brisanje zgodovine ne odstrani zaznamkov ali odprtih zavihkov. **Zasebno okno** uporablja ločene piškotke in ne zapisuje obiskov ali seje. Zaznamki in nastavitve so v njem na voljo samo za branje. Prenesene datoteke ostanejo na disku.

## Iskanje in zgodovina

V naslovno vrstico vpiši spletni naslov ali iskalni niz in pritisni Enter. Pulse iskalni niz pošlje izbranemu iskalniku. Privzeti je **Brave Search**, na izbiro sta še DuckDuckGo in Google.

Če Pulse ne najde domene ali ne more vzpostaviti povezave, enkrat poskusi še z dodanim ali odstranjenim `www.`. Tako na primer ob nedosegljivem `https://rtvslo.si/` poskusi odpreti `https://www.rtvslo.si/` in obratno. Pri tem ohrani protokol, vrata, pot, parametre in del za `#`. Odgovor strežnika, kot je 404, ne sproži ponovnega poskusa.

S **Ctrl+H** ali klikom na uro odpri zgodovino vseh zavihkov. Poišči stran po naslovu ali URL-ju in jo odpri z dvoklikom ali gumbom **Open**. Pulse lokalno shrani zadnjih 250 različnih URL-jev, naslove strani in čas zadnjega obiska. Seznam ostane na voljo tudi po ponovnem zagonu. Z gumbom **Clear history…** in potrditvijo izbrišeš seznam. Piškotki, predpomnilnik in pomik nazaj ali naprej v odprtih zavihkih ostanejo nespremenjeni.

## Upravitelj gesel

Odpri ga s **Ctrl+Shift+P**, klikom na ključ v Windows ali gumbom **Keys** v Linuxu. Ob prvi uporabi dvakrat vpiši edinstveno glavno geslo z vsaj 15 znaki. **Pozabljenega glavnega gesla ni mogoče obnoviti.** Za nov račun vpiši spletno mesto, uporabniško ime in geslo ter izberi **Save**. Pulse gesel ne zajema iz obrazcev. Geslo izbranega računa lahko prikažeš za 15 sekund. Trezor se zaklene ob zaprtju okna ali dve minuti po odklepu.

**Po 90 dneh bo shranjeno geslo izbrisano.** Sedem dni prej se začnejo opomniki ob zagonu in nato vsakih 24 ur. Najprej spremeni geslo na spletnem mestu. Nato v trezorju izberi račun, vpiši novo geslo in klikni **Replace**. Če geslo že poteče, bo morda potrebna ponastavitev na spletnem mestu. Šifrirani podatki računa ostanejo za opomnik, dokler ne vneseš novega gesla ali z **Delete…** odstraniš računa.

Rok za vsako geslo se šteje od shranitve po sistemski uri. Pulse preverja rok ob zagonu, vsako minuto in pred prikazom gesla. Če brskalnik ni zagnan, pretečena gesla odstrani ob naslednjem zagonu. To velja za aktivno zbirko in ne posega v zunanje varnostne kopije ali obstoječa gesla v drugih upraviteljih.

Trezor je v datoteki `Pulse-Vault.db` v mapi profila WebView2 oziroma v `$XDG_DATA_HOME/pulse` na Linuxu. [Skupna koda](Pulse/vault.c) uporablja knjižnico libsodium za [izpeljavo ključa z Argon2id](https://doc.libsodium.org/password_hashing/default_phf) in [šifriranje s preverjanjem pristnosti XChaCha20-Poly1305](https://doc.libsodium.org/secret-key_cryptography/aead/chacha20-poly1305/xchacha20-poly1305_construction). Zbirka SQLite vsebuje šifrirana spletna mesta, uporabniška imena in gesla. Čas shranitve in stanje poteka sta vidna tudi pri zaklenjenem trezorju. Trezor še ni bil neodvisno varnostno pregledan.

## Prva gradnja za Windows x64

### 1. Pripravi orodja

- Namesti [PowerShell 7](https://learn.microsoft.com/en-us/powershell/scripting/install/install-powershell-on-windows) in [7-Zip x64](https://www.7-zip.org/). Za 7-Zip uporabi privzeto namestitveno mapo ali dodaj `7z.exe` na `PATH`.
- Namesti Python 3.8 ali novejši in preveri, da deluje ukaz `python --version`.
- V [Visual Studio Installerju](https://learn.microsoft.com/en-us/cpp/build/vscpp-step-0-installation) za Visual Studio ali Build Tools izberi **Desktop development with C++**. Preveri, da sta vključena prevajalnik MSVC za x64/x86 in Windows 10 ali 11 SDK.
- Za kloniranje potrebuješ [Git za Windows](https://git-scm.com/download/win). Za prenos odvisnosti mora biti na voljo tudi `curl.exe`.
- Za brskanje in preizkus `-Smoke` potrebuješ [WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/). Če ga še nimaš, namesti različico **Evergreen x64**.

### 2. Pridobi izvorno kodo

V novem oknu PowerShella kloniraj repozitorij in se premakni v njegovo mapo.

```powershell
git clone https://github.com/dejancencelj/blood_mmc_browser.git
Set-Location .\blood_mmc_browser
```

Če že imaš lokalno kopijo ali si na GitHubu izbral **Code → Download ZIP**, odpri PowerShell v korenski mapi projekta. V njej morata biti mapi `Pulse` in `windows`.

### 3. Zgradi brskalnik

```powershell
pwsh -NoProfile -File .\windows\build.ps1
```

Ob prvi gradnji [skripta](windows/build.ps1) prenese približno 537 MB orodij in knjižnic. V mapo `build\` razširi [Blood 0.0.28](https://github.com/anomalyco/blood/releases/tag/v0.0.28), LLVM 19.1.7, libsodium 1.0.23 in WebView2 SDK. Pred razširitvijo preveri kontrolne vsote SHA-256. Vsako različico prevajalnika Blood shrani v svojo mapo, zato ob nadgradnji ni treba brisati prejšnje različice.

Skripta samodejno izvede `blood check`, `blood lint` in `blood test`. Po uspešni gradnji izpiše poti in kontrolni vsoti za `Pulse.exe` in `Pulse-windows-x64.zip`.

Ob začetku gradnje [skripta za številčenje](Pulse/build_version.py) rezervira naslednjo prosto številko za lokalni datum. Prva gradnja dneva dobi `+1`. Obe platformi v isti delovni kopiji delita števec v `Pulse/.builds/`. Tudi prekinjena gradnja obdrži številko. Različica se ob zagonu programa ne spremeni.

Za javno izdajo pred gradnjo osveži lokalne oznake z `git fetch --tags`. Števec upošteva obstoječe oznake oblike `vYYMMDD+N`. Za oznako izdaje uporabi `v` in vrednost `ProductVersion` iz lastnosti zgrajenega programa. Ime paketa za posodobitve ostaja `Pulse-windows-x64.zip`.

### 4. Zaženi Pulse

```powershell
.\Pulse-windows-x64\Pulse.exe
```

Če je prejšnja različica med gradnjo odprta, je novi program lahko v `Pulse-windows-x64-AdBlock\Pulse.exe`. Če sta odprti obe kopiji, ga skripta shrani v `build\Pulse-windows-x64\Pulse.exe`. Uporabi pot iz zaključnega izpisa skripte.

Ikona [Pulse](windows/Pulse.ico) je vgrajena v program. V zgornji in levi vrstici zavihkov Pulse prikaže ikono spletnega mesta, kadar jo posreduje WebView2. Za strani brez ikone uporabi globus.

Za prenos na drug računalnik uporabi `Pulse-windows-x64.zip` iz korenske mape. Vsebuje program, [navodila za uporabo](windows/README-sl.txt) in licence.

## Dodajanje iger

Za novo igro shrani sliko JPEG v razmerju 16 : 9 v [Pulse/games](Pulse/games). V imenu uporabi male črke od a do z, številke ali podčrtaje. Dodaj vrstico `GAME("Naslov igre", "https://example.com/", ime_slike),` v seznam [pulse_games](Pulse/games.h). Zadnje polje je ime slike brez končnice `.jpg`. Ob naslednji gradnji se bo kartica prikazala v obeh različicah brskalnika.

## Dodatni preizkus brskalnika

Za preverjanje končnega ZIP-a potrebuješ še [Python 3.10 ali novejši](https://www.python.org/downloads/windows/), dostopen z ukazom `python`. Preizkus lahko vključiš že pri prvi gradnji z dodatkom `-Smoke`.

```powershell
pwsh -NoProfile -File .\windows\build.ps1 -Smoke
```

Možnost `-Smoke` zažene [preizkus trezorja s simulirano uro](tests/vault_test.c). Nato [preizkus brskalnika](windows/smoke.py) zažene program iz razpakiranega ZIP-a z začasnim profilom, izmišljenimi gesli in lokalnim spletnim strežnikom. Med drugim preveri zaznamke, obnovo seje, prenos v izbrano mapo, ločitev zasebnih piškotkov in brisanje piškotkov. Zadnja vrstica uspešnega preizkusa je `PASS clean exit`.

## Pogoste težave

| Težava | Rešitev |
| --- | --- |
| Ukaz `pwsh` ni prepoznan | Namesti PowerShell 7 in ponovno odpri terminal. |
| Skripta ne najde `cl.exe` ali `vcvars64.bat` | V Visual Studio Installerju izberi **Modify** in preveri komponente C++ iz prvega koraka. |
| Blood izpiše `cache directory … is inside checkout` | Če si nastavil `BLOOD_CACHE_DIR`, izberi mapo zunaj repozitorija ali v trenutnem oknu zaženi `Remove-Item Env:BLOOD_CACHE_DIR`, da Blood uporabi privzeto lokacijo. |
| Prenos se je prekinil ali se SHA-256 ne ujema | V mapi `build\` izbriši samo datoteko, navedeno v napaki, in ponovi gradnjo. Če se napaka ponovi, preveri vir prenosa. |
| Brskalnik se odpre, strani pa se ne naložijo zaradi manjkajočega WebView2 | Namesti WebView2 Runtime in ponovno zaženi Pulse. Skripta za gradnjo prenese samo SDK. |
