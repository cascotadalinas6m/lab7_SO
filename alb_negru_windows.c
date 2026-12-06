#define _WIN32_WINNT 0x0600
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define NR_FIRE_IMPLICIT 14

/* Cele doua tipuri posibile pentru un fir de executie */
typedef enum {
    TIP_ALB = 0,
    TIP_NEGRU = 1
} TipFir;

/* Structura prin care trimitem parametrii fiecarui fir la pornire */
typedef struct {
    int id;                   /* numarul firului (1, 2, ...), util pentru afisare */
    TipFir tip;               /* TIP_ALB sau TIP_NEGRU */
    int intarziere_sosire_ms; /* dupa cate ms cere firul acces la resursa */
    int durata_utilizare_ms;  /* cate ms foloseste resursa (timp finit) */
} DateFir;

/*
 * Sincronizare de tip Monitor folosind primitive native Win32:
 * - cs (CRITICAL_SECTION): echivalentul mutex-ului din POSIX; protejeaza
 *   variabilele globale de stare (active_*, waiting_*, lot_*), astfel
 *   incat doua fire sa nu le modifice simultan.
 * - cond_alb / cond_negru (CONDITION_VARIABLE): cozi de asteptare separate
 *   pentru fiecare tip de fir, ca sa trezim selectiv doar ALB sau doar NEGRU.
 */
CRITICAL_SECTION cs;
CONDITION_VARIABLE cond_alb;
CONDITION_VARIABLE cond_negru;

int active_alb = 0;    /* cate fire ALB folosesc resursa chiar acum */
int active_negru = 0;  /* cate fire NEGRU folosesc resursa chiar acum */
int waiting_alb = 0;   /* cate fire ALB asteapta la coada sa intre */
int waiting_negru = 0; /* cate fire NEGRU asteapta la coada sa intre */

/*
 * Contoare de lot (bilete de acces) pentru protectia impotriva starvation:
 * Cand o culoare elibereaza resursa si cealalta culoare asteapta la coada,
 * salvam aici cate fire din culoarea opusa au voie sa intre in tura urmatoare.
 * Astfel:
 * 1) Toate firele care asteptau din acel tip intra simultan in resursa;
 * 2) Firele noi sosite mai tarziu nu primesc bilet in acest lot, deci nu pot
 *    bloca la infinit firele de celalalt tip.
 */
int lot_alb = 0;
int lot_negru = 0;

/* Protocolul de intrare in resursa pentru un fir ALB */
void intra_alb(int id) {
    EnterCriticalSection(&cs);

    /*
     * Cerinta: "Evitati situatiile incomode in care accesul unui fir este
     * refuzat chiar daca nu exista un alt fir al alt tip."
     *
     * Daca nu exista niciun fir NEGRU in resursa (active_negru == 0), nici
     * la coada (waiting_negru == 0) si nici in curs de trezire (lot_negru == 0),
     * firul ALB intra imediat, chiar daca mai sunt si alte fire ALB inauntru.
     */
    if (active_negru == 0 && waiting_negru == 0 && lot_negru == 0) {
        active_alb++;
    } else {
        /* Altfel, firul se aseaza la coada si asteapta randul lotului ALB */
        waiting_alb++;

        /*
         * Folosim 'while' (nu 'if') deoarece si in Windows pot aparea treziri
         * false (spurious wakeups) si trebuie sa reverificam conditia dupa
         * ce firul reintra in CRITICAL_SECTION.
         */
        while (active_negru > 0 || lot_alb == 0) {
            SleepConditionVariableCS(&cond_alb, &cs, INFINITE);
        }

        waiting_alb--;
        lot_alb--;    /* consuma un bilet din lotul curent */
        active_alb++;
    }

    printf("[ALB   #%02d] A INTRAT | activi: alb=%d, negru=%d | asteapta: alb=%d, negru=%d\n",
           id, active_alb, active_negru, waiting_alb, waiting_negru);
    fflush(stdout);

    LeaveCriticalSection(&cs);
}

/* Protocolul de iesire din resursa pentru un fir ALB */
void iese_alb(int id) {
    EnterCriticalSection(&cs);

    active_alb--;
    printf("[ALB   #%02d] A IESIT  | activi: alb=%d, negru=%d | asteapta: alb=%d, negru=%d\n",
           id, active_alb, active_negru, waiting_alb, waiting_negru);
    fflush(stdout);

    /*
     * Cerinta: "Utilizarea resursei nu este preemptibila."
     * Firele active nu sunt intrerupte; abia cand ultimul fir ALB termina si
     * paraseste resursa (active_alb == 0), predam accesul urmatorului lot.
     * Prioritate au firele NEGRU (daca asteapta) pentru a preveni starvation-ul.
     */
    if (active_alb == 0) {
        if (waiting_negru > 0) {
            lot_negru = waiting_negru;
            WakeAllConditionVariable(&cond_negru); /* trezeste toate firele NEGRU de la coada */
        } else if (waiting_alb > 0) {
            lot_alb = waiting_alb;
            WakeAllConditionVariable(&cond_alb);
        }
    }

    LeaveCriticalSection(&cs);
}

/* Protocolul de intrare in resursa pentru un fir NEGRU (simetric cu ALB) */
void intra_negru(int id) {
    EnterCriticalSection(&cs);

    /* Daca nu exista niciun fir ALB activ, la coada sau in curs de trezire, intra direct */
    if (active_alb == 0 && waiting_alb == 0 && lot_alb == 0) {
        active_negru++;
    } else {
        waiting_negru++;
        while (active_alb > 0 || lot_negru == 0) {
            SleepConditionVariableCS(&cond_negru, &cs, INFINITE);
        }
        waiting_negru--;
        lot_negru--;
        active_negru++;
    }

    printf("[NEGRU #%02d] A INTRAT | activi: alb=%d, negru=%d | asteapta: alb=%d, negru=%d\n",
           id, active_alb, active_negru, waiting_alb, waiting_negru);
    fflush(stdout);

    LeaveCriticalSection(&cs);
}

/* Protocolul de iesire din resursa pentru un fir NEGRU (simetric cu ALB) */
void iese_negru(int id) {
    EnterCriticalSection(&cs);

    active_negru--;
    printf("[NEGRU #%02d] A IESIT  | activi: alb=%d, negru=%d | asteapta: alb=%d, negru=%d\n",
           id, active_alb, active_negru, waiting_alb, waiting_negru);
    fflush(stdout);

    /* Ultimul fir NEGRU care iese cedeaza resursa catre firele ALB, daca exista */
    if (active_negru == 0) {
        if (waiting_alb > 0) {
            lot_alb = waiting_alb;
            WakeAllConditionVariable(&cond_alb);
        } else if (waiting_negru > 0) {
            lot_negru = waiting_negru;
            WakeAllConditionVariable(&cond_negru);
        }
    }

    LeaveCriticalSection(&cs);
}

/*
 * Simuleaza lucrul efectiv cu resursa partajata.
 * Firul pastreaza resursa pana termina (nepreemptibil) pe o durata finita.
 */
void foloseste_resursa(int durata_ms) {
    Sleep((DWORD)durata_ms);
}

/* Functia executata de fiecare fir creat cu CreateThread */
DWORD WINAPI rutina_fir(LPVOID arg) {
    DateFir* date = (DateFir*)arg;

    /* Simulam sosirea firelor in orice secventa si la momente aleatorii */
    Sleep((DWORD)date->intarziere_sosire_ms);

    if (date->tip == TIP_ALB) {
        intra_alb(date->id);
        foloseste_resursa(date->durata_utilizare_ms);
        iese_alb(date->id);
    } else {
        intra_negru(date->id);
        foloseste_resursa(date->durata_utilizare_ms);
        iese_negru(date->id);
    }

    free(date);
    return 0;
}

int main(int argc, char* argv[]) {
    int nr_fire = NR_FIRE_IMPLICIT;

    /* Putem specifica numarul de fire in linia de comanda (ex: alb_negru_windows.exe 25) */
    if (argc > 1) {
        nr_fire = atoi(argv[1]);
        if (nr_fire <= 0) {
            fprintf(stderr, "Eroare: numarul de fire trebuie sa fie pozitiv.\n");
            return 1;
        }
    }

    srand((unsigned int)time(NULL));

    /* Initializam primitivele de sincronizare Win32 */
    InitializeCriticalSection(&cs);
    InitializeConditionVariable(&cond_alb);
    InitializeConditionVariable(&cond_negru);

    HANDLE* fire = (HANDLE*)malloc((size_t)nr_fire * sizeof(HANDLE));
    if (fire == NULL) {
        perror("malloc");
        DeleteCriticalSection(&cs);
        return 1;
    }

    printf("Simulare pornita cu %d fire (ALB si NEGRU)...\n\n", nr_fire);

    for (int i = 0; i < nr_fire; i++) {
        DateFir* date = (DateFir*)malloc(sizeof(DateFir));
        if (date == NULL) {
            perror("malloc");
            free(fire);
            DeleteCriticalSection(&cs);
            return 1;
        }

        date->id = i + 1;
        date->tip = (rand() % 2 == 0) ? TIP_ALB : TIP_NEGRU;
        date->intarziere_sosire_ms = rand() % 350;       /* sosire intre 0 si 350 ms */
        date->durata_utilizare_ms = 200 + (rand() % 250); /* lucru intre 200 si 450 ms */

        fire[i] = CreateThread(NULL, 0, rutina_fir, date, 0, NULL);
        if (fire[i] == NULL) {
            fprintf(stderr, "Eroare la CreateThread (cod %lu).\n", GetLastError());
            free(date);
            free(fire);
            DeleteCriticalSection(&cs);
            return 1;
        }
    }

    /*
     * Firul principal asteapta finalizarea tuturor firelor create.
     * Folosim WaitForSingleObject in bucla in loc de WaitForMultipleObjects
     * deoarece WaitForMultipleObjects are limita maxima de 64 de fire (MAXIMUM_WAIT_OBJECTS).
     */
    for (int i = 0; i < nr_fire; i++) {
        WaitForSingleObject(fire[i], INFINITE);
        CloseHandle(fire[i]);
    }

    /* Eliberam resursele (in Win32 CONDITION_VARIABLE nu necesita functie de distrugere) */
    free(fire);
    DeleteCriticalSection(&cs);

    printf("\nGata: toate cele %d fire au accesat resursa fara starvation.\n", nr_fire);
    return 0;
}
