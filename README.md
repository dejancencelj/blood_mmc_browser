# Pulse

Pulse je spletni brskalnik z zavihki. Različica za Windows x64 uporablja Blood, C++ in Microsoft Edge WebView2 ter ima vgrajen AdBlock. Za Linux glej [navodila za gradnjo in testiranje](Pulse/README.md#build-and-test).

## Iskanje in zgodovina

V naslovno vrstico vpiši spletni naslov ali iskalni niz in pritisni Enter. Pulse iskalni niz pošlje iskalniku **Brave Search**.

S **Ctrl+H** ali klikom na uro odpri zgodovino vseh zavihkov. Poišči stran po naslovu ali URL-ju in jo odpri z dvoklikom ali gumbom **Open**. Pulse lokalno shrani zadnjih 250 različnih URL-jev, naslove strani in čas zadnjega obiska. Seznam ostane na voljo tudi po ponovnem zagonu. Z gumbom **Clear history…** in potrditvijo izbrišeš seznam. Piškotki, predpomnilnik in pomik nazaj ali naprej v odprtih zavihkih ostanejo nespremenjeni.

## Prva gradnja za Windows x64

### 1. Pripravi orodja

- Namesti [PowerShell 7](https://learn.microsoft.com/en-us/powershell/scripting/install/install-powershell-on-windows) in [7-Zip x64](https://www.7-zip.org/). Za 7-Zip uporabi privzeto namestitveno mapo ali dodaj `7z.exe` na `PATH`.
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

Ob prvi gradnji [skripta](windows/build.ps1) prenese približno 490 MB orodij in knjižnic. V mapo `build\` razširi Blood 0.0.26, LLVM 19.1.7 in WebView2 SDK. Pred razširitvijo preveri kontrolne vsote SHA-256. Pri naslednjih gradnjah že prenesena orodja uporabi znova.

Skripta samodejno izvede `blood check`, `blood lint` in `blood test`. Po uspešni gradnji izpiše poti in kontrolni vsoti za `Pulse.exe` in `Pulse-windows-x64.zip`.

### 4. Zaženi Pulse

```powershell
.\Pulse-windows-x64\Pulse.exe
```

Če je prejšnja različica med gradnjo odprta, je novi program lahko v `Pulse-windows-x64-AdBlock\Pulse.exe`. Uporabi pot iz zaključnega izpisa skripte.

Za prenos na drug računalnik uporabi `Pulse-windows-x64.zip` iz korenske mape. Vsebuje program, [navodila za uporabo](windows/README-sl.txt) in licence.

## Dodatni preizkus brskalnika

Za preverjanje končnega ZIP-a potrebuješ še [Python 3.10 ali novejši](https://www.python.org/downloads/windows/), dostopen z ukazom `python`. Preizkus lahko vključiš že pri prvi gradnji z dodatkom `-Smoke`.

```powershell
pwsh -NoProfile -File .\windows\build.ps1 -Smoke
```

[Preizkus](windows/smoke.py) zažene program iz razpakiranega ZIP-a z začasnim profilom in lokalnim spletnim strežnikom. Preveri JavaScript, zavihke, blokiranje oglasov, iskanje po zgodovini, ponovno odpiranje strani in brisanje seznama po ponovnem zagonu. Zadnja vrstica uspešnega preizkusa je `PASS clean exit`.

## Pogoste težave

| Težava | Rešitev |
| --- | --- |
| Ukaz `pwsh` ni prepoznan | Namesti PowerShell 7 in ponovno odpri terminal. |
| Skripta ne najde `cl.exe` ali `vcvars64.bat` | V Visual Studio Installerju izberi **Modify** in preveri komponente C++ iz prvega koraka. |
| Blood izpiše `cache directory … is inside checkout` | Če si nastavil `BLOOD_CACHE_DIR`, izberi mapo zunaj repozitorija ali v trenutnem oknu zaženi `Remove-Item Env:BLOOD_CACHE_DIR`, da Blood uporabi privzeto lokacijo. |
| Prenos se je prekinil ali se SHA-256 ne ujema | V mapi `build\` izbriši samo datoteko, navedeno v napaki, in ponovi gradnjo. Če se napaka ponovi, preveri vir prenosa. |
| Brskalnik se odpre, strani pa se ne naložijo zaradi manjkajočega WebView2 | Namesti WebView2 Runtime in ponovno zaženi Pulse. Skripta za gradnjo prenese samo SDK. |
