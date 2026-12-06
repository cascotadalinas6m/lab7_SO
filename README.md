# Sincronizarea firelor de execuție (Alb / Negru)

Implementare pentru laboratorul de Sisteme de Operare a problemei de acces concurent la o resursă partajată de către două tipuri de fire de execuție (`ALB` și `NEGRU`), cu protecție împotriva fenomenului de starvation.

## De ce am folosit cross-compilarea

Sistemul principal de operare folosit pentru dezvoltare este Fedora Linux, iar Windows 11 rulează într-o mașină virtuală. Pentru a păstra întregul flux de lucru într-un singur mediu și a evita instalarea unor compilatoare sau IDE-uri voluminoase în mașina virtuală doar pentru un singur fișier sursă, am compilat executabilul de Windows direct din Fedora folosind MinGW (`x86_64-w64-mingw32-gcc`).

Deoarece codul pentru Windows folosește exclusiv primitive native din Win32 API (`<windows.h>`), fișierul `alb_negru_windows.exe` rezultat nu depinde de biblioteci externe (`.dll`) și poate fi rulat direct pe o instalare curată de Windows 11.

## Reguli de sincronizare implementate

* **Concurență și excluziune mutuală:** Mai multe fire de același tip pot utiliza resursa simultan, dar firele de tipuri diferite (`ALB` și `NEGRU`) nu o pot accesa niciodată în același timp.
* **Fără blocaje inutile:** Dacă nu există niciun fir din tipul opus activ sau la coadă, firul curent obține acces imediat, indiferent câte fire de același tip folosesc deja resursa.
* **Utilizare nepreemptibilă și finită:** Un fir care a primit acces nu poate fi întrerupt forțat; resursa este eliberată abia după ce firul își încheie execuția (pe o durată finită).
* **Protecția împotriva starvation:** La eliberarea completă a resursei de către ultimul fir activ dintr-un grup, accesul este acordat pe loturi (`lot_alb` / `lot_negru`) tuturor firelor din tipul opus aflate deja în așteptare. Firele nou sosite ulterior nu primesc acces în lotul curent, astfel încât niciun tip nu poate fi blocat la infinit.

## Structura repository-ului

* `alb_negru_linux.c` — implementarea pentru Linux folosind primitive POSIX (`pthread_mutex_t`, `pthread_cond_t`).
* `alb_negru_windows.c` — implementarea pentru Windows folosind Win32 API (`CRITICAL_SECTION`, `CONDITION_VARIABLE`).
* `alb_negru_windows.exe` — executabilul Windows generat prin cross-compilare de pe Fedora Linux.

## Compilare și rulare

### Linux (Fedora)

```bash
gcc -Wall -Wextra -O2 alb_negru_linux.c -o alb_negru_linux -pthread
./alb_negru_linux
```

Opțional, numărul de fire de execuție poate fi transmis ca argument în linia de comandă (implicit `14`):

```bash
./alb_negru_linux 25
```

### Windows 11 (cross-compilare de pe Fedora)

Generarea executabilului `.exe` din terminalul Fedora:

```bash
x86_64-w64-mingw32-gcc -Wall -Wextra -O2 alb_negru_windows.c -o alb_negru_windows.exe
```

Rularea executabilului în Windows 11 (PowerShell sau Command Prompt):

```powershell
.\alb_negru_windows.exe
```
