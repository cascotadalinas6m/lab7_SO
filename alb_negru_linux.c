#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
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
 * Sincronizare de tip Monitor folosind primitive POSIX:
 * - mutex: protejeaza toate variabilele globale de stare (active_*, waiting_*, lot_*),
 *          astfel incat doua fire sa nu le modifice simultan.
 * - cond_alb / cond_negru: cozi de asteptare separate pentru fiecare tip de fir,
 *          ca sa putem trezi selectiv doar firele ALB sau doar firele NEGRU.
 */
pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t cond_alb = PTHREAD_COND_INITIALIZER;
pthread_cond_t cond_negru = PTHREAD_COND_INITIALIZER;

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

/* Functie auxiliara POSIX pentru pauze in milisecunde */
static void asteapta_ms(int ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

/* Protocolul de intrare in resursa pentru un fir ALB */
void intra_alb(int id) {
    pthread_mutex_lock(&mutex);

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
         * Folosim 'while' (nu 'if') pentru ca in POSIX pot aparea treziri
         * false (spurious wakeups) si trebuie sa reverificam conditia dupa
         * ce firul recupereaza mutex-ul.
         */
        while (active_negru > 0 || lot_alb == 0) {
            pthread_cond_wait(&cond_alb, &mutex);
        }

        waiting_alb--;
        lot_alb--;    /* consuma un bilet din lotul curent */
        active_alb++;
    }

    printf("[ALB   #%02d] A INTRAT | activi: alb=%d, negru=%d | asteapta: alb=%d, negru=%d\n",
           id, active_alb, active_negru, waiting_alb, waiting_negru);
    fflush(stdout);

    pthread_mutex_unlock(&mutex);
}

/* Protocolul de iesire din resursa pentru un fir ALB */
void iese_alb(int id) {
    pthread_mutex_lock(&mutex);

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
            pthread_cond_broadcast(&cond_negru); /* trezeste toate firele NEGRU de la coada */
        } else if (waiting_alb > 0) {
            lot_alb = waiting_alb;
            pthread_cond_broadcast(&cond_alb);
        }
    }

    pthread_mutex_unlock(&mutex);
}

/* Protocolul de intrare in resursa pentru un fir NEGRU (simetric cu ALB) */
void intra_negru(int id) {
    pthread_mutex_lock(&mutex);

    /* Daca nu exista niciun fir ALB activ, la coada sau in curs de trezire, intra direct */
    if (active_alb == 0 && waiting_alb == 0 && lot_alb == 0) {
        active_negru++;
    } else {
        waiting_negru++;
        while (active_alb > 0 || lot_negru == 0) {
            pthread_cond_wait(&cond_negru, &mutex);
        }
        waiting_negru--;
        lot_negru--;
        active_negru++;
    }

    printf("[NEGRU #%02d] A INTRAT | activi: alb=%d, negru=%d | asteapta: alb=%d, negru=%d\n",
           id, active_alb, active_negru, waiting_alb, waiting_negru);
    fflush(stdout);

    pthread_mutex_unlock(&mutex);
}

/* Protocolul de iesire din resursa pentru un fir NEGRU (simetric cu ALB) */
void iese_negru(int id) {
    pthread_mutex_lock(&mutex);

    active_negru--;
    printf("[NEGRU #%02d] A IESIT  | activi: alb=%d, negru=%d | asteapta: alb=%d, negru=%d\n",
           id, active_alb, active_negru, waiting_alb, waiting_negru);
    fflush(stdout);

    /* Ultimul fir NEGRU care iese cedeaza resursa catre firele ALB, daca exista */
    if (active_negru == 0) {
        if (waiting_alb > 0) {
            lot_alb = waiting_alb;
            pthread_cond_broadcast(&cond_alb);
        } else if (waiting_negru > 0) {
            lot_negru = waiting_negru;
            pthread_cond_broadcast(&cond_negru);
        }
    }

    pthread_mutex_unlock(&mutex);
}

/*
 * Simuleaza lucrul efectiv cu resursa partajata.
 * Firul pastreaza resursa pana termina (nepreemptibil) pe o durata finita.
 */
void foloseste_resursa(int durata_ms) {
    asteapta_ms(durata_ms);
}

/* Functia executata de fiecare fir creat cu pthread_create */
void* rutina_fir(void* arg) {
    DateFir* date = (DateFir*)arg;

    /* Simulam sosirea firelor in orice secventa si la momente aleatorii */
    asteapta_ms(date->intarziere_sosire_ms);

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
    return NULL;
}

int main(int argc, char* argv[]) {
    int nr_fire = NR_FIRE_IMPLICIT;

    /* Putem specifica numarul de fire in linia de comanda (ex: ./alb_negru_linux 25) */
    if (argc > 1) {
        nr_fire = atoi(argv[1]);
        if (nr_fire <= 0) {
            fprintf(stderr, "Eroare: numarul de fire trebuie sa fie pozitiv.\n");
            return 1;
        }
    }

    srand((unsigned int)time(NULL));

    pthread_t* fire = malloc((size_t)nr_fire * sizeof(pthread_t));
    if (fire == NULL) {
        perror("malloc");
        return 1;
    }

    printf("Simulare pornita cu %d fire (ALB si NEGRU)...\n\n", nr_fire);

    for (int i = 0; i < nr_fire; i++) {
        DateFir* date = malloc(sizeof(DateFir));
        if (date == NULL) {
            perror("malloc");
            free(fire);
            return 1;
        }

        date->id = i + 1;
        date->tip = (rand() % 2 == 0) ? TIP_ALB : TIP_NEGRU;
        date->intarziere_sosire_ms = rand() % 350;       /* sosire intre 0 si 350 ms */
        date->durata_utilizare_ms = 200 + (rand() % 250); /* lucru intre 200 si 450 ms */

        if (pthread_create(&fire[i], NULL, rutina_fir, date) != 0) {
            perror("pthread_create");
            free(date);
            free(fire);
            return 1;
        }
    }

    /* Firul principal asteapta finalizarea tuturor firelor create */
    for (int i = 0; i < nr_fire; i++) {
        pthread_join(fire[i], NULL);
    }

    /* Eliberam resursele alocate */
    free(fire);
    pthread_mutex_destroy(&mutex);
    pthread_cond_destroy(&cond_alb);
    pthread_cond_destroy(&cond_negru);

    printf("\nGata: toate cele %d fire au accesat resursa fara starvation.\n", nr_fire);
    return 0;
}
