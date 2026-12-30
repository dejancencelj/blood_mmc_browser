Windows x64 · Blood 0.0.28

Različica pod logotipom Pulse združuje datum gradnje in njeno zaporedno
številko. Oznaka 261230+2 pomeni drugo gradnjo 30. decembra 2026.

Razširi ZIP in zaženi Pulse.exe. Če program ob prvem odpiranju strani
sporoči, da manjka Microsoft Edge WebView2 Runtime, namesti različico
Evergreen x64 s strani https://developer.microsoft.com/microsoft-edge/webview2/
in znova zaženi Pulse.

V naslovno vrstico vpiši spletni naslov ali iskalni niz in pritisni Enter.
Pulse za običajne domene uporabi HTTPS, za localhost in 127.0.0.1 pa HTTP.
Če povezava z domeno ne uspe, Pulse enkrat poskusi še z dodanim ali
odstranjenim www. Pri tem ohrani protokol, vrata, pot in parametre.
Privzeti iskalnik je Brave Search. Podatki spletnih mest
in predpomnilnik se shranjujejo v %LOCALAPPDATA%\Pulse\WebView2.

Zaznamki, zavihki in nastavitve

Nov zavihek odpreš s klikom na + za zadnjim zavihkom ali s Ctrl+T.
Na začetnem zaslonu v razdelku Games klikni Grand šverc avto LJ ali
pritisni Tab in Enter. Igra se naloži šele ob izbiri. Če si nastavil svojo
domačo stran, za vrnitev na začetni zaslon izprazni polje Home page.

Grand šverc za 3D uporablja WebGL 2. Pulse privzeto zmanjša širino in višino
izrisa igre na 80 %. Tako mora GPU izrisati 36 % manj slikovnih pik, slika
pa je lahko nekoliko mehkejša. Za polno ločljivost v Settings (Ctrl+,)
odstrani kljukico pri »Reduce GPU load in Grand šverc«, shrani in ponovno
naloži igro s F5. Velikost okna in prikaz drugih spletnih mest ostaneta enaka.
Desno od naslova je ikona s črto aktivnosti za Network. Puščica navzdol
v pladenj odpre prenose (Ctrl+J). Ime in bližnjico vidiš ob prehodu z miško.
Za navpične zavihke v Settings (Ctrl+,) označi Show tabs in the left sidebar
in klikni Save. Položaj se ohrani tudi po ponovnem zagonu. Za vrnitev na vrh
odstrani kljukico in shrani. Vrstni red zavihkov spremeniš z vlečenjem.

Z zvezdico ali Ctrl+D dodaj oziroma odstrani prikazano stran. Zaznamek
odpreš s klikom v vrstici. Dodatne zaznamke najdeš pod ».
V meniju ··· izberi Settings ali pritisni Ctrl+, za izbiro iskalnika
(Brave Search, DuckDuckGo ali Google), domače strani in mape za prenose.
Vpiši celoten naslov HTTP ali HTTPS in polno pot do obstoječe mape.
Prazni polji uporabita začetni zaslon Pulse in sistemsko mapo za prenose.
Domača stran se odpre v novem zavihku ali ob zagonu brez shranjene seje.

Ob zaprtju okna se shranijo naslovi odprtih strani in izbrani zavihek.
Po ponovnem zagonu se ostali zavihki naložijo ob izbiri. Ctrl+W na zadnjem
zavihku izprazni sejo. Izklop možnosti Restore open tabs at startup izbriše
shranjeno sejo. Zaznamki, naslovi seje in nastavitve so brez šifriranja
v Pulse-Browser.db v mapi profila. Brisanje zgodovine jih ne odstrani.

Zasebno okno uporablja WebView2 InPrivate. Zasebni obiski in seja se ne
shranjujejo, zaznamke lahko odpiraš, prenesene datoteke ostanejo na disku.
Ctrl+Shift+Delete po potrditvi izbriše piškotke in predpomnilnik profila.
S tem se lahko odjaviš s spletnih mest.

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

Omrežne zahteve

V meniju ··· izberi Network ali pritisni Ctrl+Shift+E. Okno se osvežuje
vsako sekundo in sledi aktivnemu zavihku. Prikaže dokument in do 250 virov
iz meritev strani. Velikost pomeni velikost telesa odgovora pred morebitnim
razširjanjem stisnjenih podatkov. Pomišljaj pomeni, da podatek ni na voljo.
Parametri za ? in del za # so skriti. Pulse seznama ne shranjuje.

Bližnjice
  Ctrl+L                     Izberi naslov
  Ctrl+D                     Dodaj ali odstrani zaznamek
  Ctrl+Shift+T               Znova odpri zaprti zavihek
  Ctrl+J                     Preglej ali prekliči prenose, odpri datoteko
  Ctrl+Shift+E               Prikaži omrežne zahteve strani
  Ctrl+F                     Poišči besedilo na strani
  Ctrl+Shift+N               Novo zasebno okno
  Ctrl+Shift+Delete          Izbriši piškotke in predpomnilnik
  Ctrl+,                     Nastavitve
  Alt+Home                   Domača stran
  Ctrl+H                     Odpri zgodovino
  Ctrl+Shift+P               Odpri upravitelja gesel
  Ctrl+T / Ctrl+W            Odpri ali zapri zavihek
  Ctrl+Tab / Ctrl+Shift+Tab  Naslednji ali prejšnji zavihek
  Alt+levo / Alt+desno       Nazaj ali naprej
  Ctrl+R ali F5 / Esc        Osveži ali ustavi nalaganje
  Ctrl+F5                    Izbriši predpomnilnik HTTP profila in osveži
                             stran brez brisanja piškotkov
  Ctrl+plus / Ctrl+minus     Povečaj ali pomanjšaj prikaz
  Ctrl+0                     Ponastavi povečavo

Zavihke lahko razvrstiš z vlečenjem in zapreš s srednjim klikom.
Vrstico z zavihki lahko pregledaš tudi s kolescem miške.

Windows različica uporablja izvirno logiko Pulse v jeziku Blood in
vmesnik Win32 v C++ z Microsoft Edge WebView2. Program je poskusna
različica brez digitalnega podpisa. Licence so v priloženi mapi licenses.
