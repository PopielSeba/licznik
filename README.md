# tomtom-speedo

Prosty **prędkościomierz GPS** dla starych nawigacji TomTom z OpenTom/navcore Linux
(testowane na: TomTom ONE XXL, ekran 480×272, ARM OABI, glibc 2.3.2, kernel 2.4).

Okrągła tarcza + wskazówka + duże cyfry **km/h**, oraz liczniki:
- **TRIP** – dzienny, resetowalny (dotknięcie dolnej-lewej ćwiartki ekranu),
- **TOTAL** – całkowity, trwały (zapisywany co 5 s i przy wyjściu).

Prędkość i dystans liczone z NMEA (`/var/run/gpspipe`, demon `gltt`).

## Jak to zbudować

Nie da się tego zbudować zwykłym kompilatorem — potrzebny jest prehistoryczny
toolchain TomToma (`gcc-3.3.4 / glibc-2.3.2`, ARM OABI). Dlatego build idzie
w **GitHub Actions** (Ubuntu 18.04 + 32-bit), który:
1. pobiera toolchain TomToma,
2. kompiluje `speedo.c`, linkując z bibliotekami SDL/SDL_ttf/freetype z urządzenia
   (`sdk/lib/`, dokładnie te, pod którymi program działa na TomTomie),
3. publikuje gotową binarkę jako Release `speedo-latest` (`speedo`, `speedo.ttf`, `speedo.sh`).

Wystarczy wypchnąć repo na GitHub — workflow odpali się sam (`.github/workflows/build.yml`).

## Jak wgrać na urządzenie

Skopiuj z Release do `/mnt/sdcard/opentom/` na TomTomie:
- `speedo`      → `opentom/bin/speedo` (chmod +x)
- `speedo.ttf`  → `opentom/speedo.ttf`
- `speedo.sh`   → `opentom/bin/speedo.sh` (chmod +x)

Uruchomienie testowe z menu (albo ustaw jako HOME, podmieniając uruchamianie w `opentom/start.sh`).
Program działa jako klient nano-X (jak Navit), na pełnym ekranie.

## Sterowanie (dotyk, rogi ekranu)
- **Lewy-górny róg** – przełącz tryb: licznik ⇄ sport.
- **Prawy-górny róg** – wyjście (powrót do menu).
- **Lewy-dolny róg** – reset: w liczniku kasuje TRIP, w trybie sport kasuje bieżący pomiar.
- Prędkość pojawia się po złapaniu fiksu GPS (na zewnątrz / w aucie).

## Tryb sportowy (przyspieszenie)
Domyślnie uruchamia się zwykły licznik (prędkość + TRIP + TOTAL). Przełącznik
(lewy-górny róg) włącza pomiar czasów przyspieszenia: **0–30 km/h**, a dalej co
20 km/h aż do **200 km/h** (0–50, 0–70, …, 0–190, 0–200). Pomiar startuje sam, gdy
ruszasz z miejsca, i zeruje się po zatrzymaniu (albo ręcznie lewym-dolnym rogiem).

Uwaga: demon GPS podaje próbkę co ok. 2 s, więc czasy liczone są z **interpolacją**
między próbkami — są przybliżone (dokładność rzędu ułamka sekundy do ~1 s).

## Autostart
Licznik można uruchamiać automatycznie po starcie urządzenia – `opentom/start.sh`
odpala `speedo.sh` przed wejściem w menu. Wyłącznik awaryjny: utworzenie pliku
`opentom/no_speedo` pomija autostart i od razu pokazuje menu.

## Struktura
```
speedo.c                  – kod programu (SDL 1.2 + SDL_ttf)
assets/speedo.ttf         – font cyfr (DejaVu Sans Bold)
sdk/include/SDL/          – nagłówki SDL 1.2 + SDL_ttf (do kompilacji)
sdk/lib/                  – biblioteki .so z urządzenia (do linkowania)
build.sh                  – skrypt cross-build
device/speedo.sh          – launcher na urządzeniu
.github/workflows/build.yml – CI (cross-build + Release)
```

## Dostrajanie
W `speedo.c` na górze są stałe: `MAX_KMH`, `CX/CY/RADIUS` (położenie/rozmiar tarczy),
kolory, ścieżki plików liczników. Po zmianie — push, CI zbuduje nową wersję.

## Licencja
Kod: do dowolnego użytku. Font: DejaVu (bitstream/public).
SDL/SDL_ttf/FreeType: LGPL/FTL (biblioteki pochodzą z projektu OpenTom/NavitTom).
