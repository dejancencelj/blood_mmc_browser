Pulse 0.3.0 za Windows x64

Razširi ZIP in zaženi Pulse.exe. Če program ob prvem odpiranju strani
sporoči, da manjka Microsoft Edge WebView2 Runtime, namesti različico
Evergreen x64 s strani https://developer.microsoft.com/microsoft-edge/webview2/
in znova zaženi Pulse.

V naslovno vrstico vpiši spletni naslov ali iskalni niz in pritisni Enter.
Pulse za običajne domene uporabi HTTPS, za localhost in 127.0.0.1 pa HTTP.
Iskalni niz po potrditvi pošlje iskalniku Brave Search. Podatki spletnih mest
in predpomnilnik se shranjujejo v %LOCALAPPDATA%\Pulse\WebView2.

Zgodovina

Klikni uro ob naslovni vrstici ali pritisni Ctrl+H. Vpiši del naslova
strani ali URL-ja in odpri zadetek z dvoklikom ali gumbom Open.
Pulse si za vse zavihke zapomni zadnjih 250 različnih spletnih naslovov.
Ob ponovnem obisku se stran premakne na vrh seznama.

URL-ji, vključno z iskalnimi nizi, naslovi strani in čas zadnjega obiska
so shranjeni kot navadno besedilo v datoteki Pulse-History.tsv v mapi
profila WebView2. Za izbris seznama izberi Clear history… in potrdi.
Piškotki, predpomnilnik in zgodovina pomika nazaj ali naprej v odprtih
zavihkih ostanejo nespremenjeni.

Upravitelj gesel

Klikni ključ ali pritisni Ctrl+Shift+P. Ob prvi uporabi izberi edinstveno
glavno geslo z vsaj 15 znaki in ga potrdi. Če ga pozabiš, trezorja ne bo
mogoče obnoviti. Vnesi spletno mesto, uporabniško ime in geslo ter klikni
Save. Pulse gesel ne zajema iz spletnih obrazcev. Za prikaz gesla izberi
račun in Show for 15 s. Lock takoj zaklene trezor. Ta se sam zaklene tudi
ob zaprtju okna ali dve minuti po odklepu.

Po 90 dneh od shranitve Pulse izbriše geslo iz trezorja. Sedem dni pred
iztekom te začne opozarjati ob zagonu in nato vsakih 24 ur. Geslo najprej
spremeni na spletnem mestu. Nato izberi račun v Pulse, vpiši novo geslo
in izberi Replace. Če geslo poteče, ga bo morda treba ponastaviti na
spletnem mestu. Oznaka računa ostane za opomnik do zamenjave gesla ali
izbrisa računa z Delete… v trezorju.

Pulse rok preveri ob zagonu, vsako minuto in pred prikazom gesla. Če je
zaprt, pretečena gesla izbriše ob naslednjem zagonu. To ne spremeni gesel
na spletnih mestih in ne izbriše zunanjih varnostnih kopij.

Datoteka Pulse-Vault.db v mapi profila WebView2 vsebuje šifrirane podatke
o računih in geslih. Čas shranitve je viden tudi pri zaklenjenem trezorju.
Trezor še ni bil neodvisno varnostno pregledan.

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
  Ctrl+H                     Odpri zgodovino
  Ctrl+Shift+P               Odpri upravitelja gesel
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
