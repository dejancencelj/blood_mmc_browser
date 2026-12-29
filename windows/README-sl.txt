Pulse 0.3.0 za Windows x64

Razširi ZIP in zaženi Pulse.exe. Če program ob prvem odpiranju strani
sporoči, da manjka Microsoft Edge WebView2 Runtime, namesti različico
Evergreen x64 s strani https://developer.microsoft.com/microsoft-edge/webview2/
in znova zaženi Pulse.

V naslovno vrstico vpiši spletni naslov ali iskalni niz in pritisni Enter.
Pulse za običajne domene uporabi HTTPS, za localhost in 127.0.0.1 pa HTTP.
Iskalni niz po potrditvi pošlje iskalniku DuckDuckGo. Podatki spletnih mest
in predpomnilnik se shranjujejo v %LOCALAPPDATA%\Pulse\WebView2.

Blokiranje oglasov

AdBlock je privzeto vklopljen. Številka ob ščitu desno od naslovne vrstice
prikazuje število blokiranih omrežnih zahtev med trenutnim ogledom strani.
Klik na ščit ali Ctrl+Shift+A spremeni nastavitev za trenutno domeno in
osveži stran. Če na strani kaj manjka, poskusi z izklopom. Napis »AdBlock
off« pomeni, da so oglasi na tej domeni dovoljeni. Ponovni klik odstrani
izjemo. Izjeme so v datoteki Pulse-AdBlock.ini v mapi profila WebView2.

Pulse uporablja vgrajen seznam AdAway, dodatne oglasne domene in pravila
za pogoste spletne pasice. Seznam se posodobi ob novi gradnji z novimi
pravili. Oglasov, združenih z videoposnetkom ali vsebino same strani,
ne more vedno ločiti od vsebine.

Bližnjice
  Ctrl+L                     Izberi naslov
  Ctrl+T / Ctrl+W            Odpri ali zapri zavihek
  Ctrl+Tab / Ctrl+Shift+Tab  Naslednji ali prejšnji zavihek
  Alt+levo / Alt+desno       Nazaj ali naprej
  Ctrl+R ali F5 / Esc        Osveži ali ustavi nalaganje
  Ctrl+plus / Ctrl+minus     Povečaj ali pomanjšaj prikaz
  Ctrl+0                     Ponastavi povečavo

Zavihke lahko razvrstiš z vlečenjem in zapreš s srednjim klikom.
Vrstico z zavihki lahko pregledaš tudi s kolescem miške.

Windows različica uporablja izvirno logiko Pulse v jeziku Blood in
vmesnik Win32 v C++ z Microsoft Edge WebView2. Program je poskusna
različica brez digitalnega podpisa. Licence so v priloženi mapi licenses.
