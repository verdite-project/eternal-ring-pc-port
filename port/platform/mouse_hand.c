/* The mouse's turn of the view, read and taken (port/include/port/mouse_hand.h). After Holyland's and Citadel's
   mouse_lead.c (github.com/verdite-project/holyland and citadel, MIT). */
#ifdef _WIN32
#include <windows.h>
#else
#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#endif

#include "port/mouse_hand.h"

#ifdef _WIN32
static SRWLOCK lock = SRWLOCK_INIT;
#define LOCK() AcquireSRWLockExclusive(&lock)
#define UNLOCK() ReleaseSRWLockExclusive(&lock)
#else
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&lock)
#define UNLOCK() pthread_mutex_unlock(&lock)
#endif

#define READINGS 512 /* a quarter of a second at one every half millisecond */
#define JUST_BEFORE 1e-6

typedef struct {
    double at, hand[2];
} Reading;

/* Under the lock */
static Reading readings[READINGS]; /* a ring: the next goes to count % READINGS */
static unsigned long long count;
static double hand[2], taken[2];
static int follows;

static Reading *back(unsigned long long k) {
    return &readings[(count - 1 - k) % READINGS];
}

static void note(double at) {
    if (count > 0 && back(0)->at >= at) {
        back(0)->hand[0] = hand[0];
        back(0)->hand[1] = hand[1];
        return;
    }
    /* (a mouse that lies still keeps two readings, the newest moving on) */
    if (count > 1 && back(0)->hand[0] == hand[0] && back(0)->hand[1] == hand[1] && back(1)->hand[0] == hand[0] &&
        back(1)->hand[1] == hand[1]) {
        back(0)->at = at;
        return;
    }
    count++;
    *back(0) = (Reading){at, {hand[0], hand[1]}};
}

void port_hand_read(double at, double right, double up) {
    LOCK();
    if (right != 0.0 || up != 0.0) {
        if (count == 0 || back(0)->at < at - 0.002) {
            note(at - JUST_BEFORE); /* (it lay still until now; one read all the time moves evenly between its readings) */
        }
        hand[0] += right;
        hand[1] += up;
    }
    note(at);
    UNLOCK();
}

void port_hand_dropped(void) {
    LOCK();
    /* (what was not taken is no turn: the view was never told of it) */
    hand[0] = taken[0];
    hand[1] = taken[1];
    if (count > 0) {
        note(back(0)->at + JUST_BEFORE);
    }
    UNLOCK();
}

void port_hand_taken(void) {
    LOCK();
    taken[0] = hand[0];
    taken[1] = hand[1];
    UNLOCK();
}

void port_hand_turned_view(void) {
    follows = 1; /* (the game's thread's alone) */
}

void port_hand_of_frame(double out[2], int *follows_out) {
    LOCK();
    out[0] = taken[0];
    out[1] = taken[1];
    UNLOCK();
    *follows_out = follows;
    follows = 0;
}

int port_hand_at(double at, double out[2]) {
    int known;

    LOCK();
    known = count > 0;
    if (known) {
        unsigned long long most = count < READINGS ? count : READINGS, k = 0;

        while (k + 1 < most && back(k)->at > at) {
            k++;
        }
        out[0] = back(k)->hand[0];
        out[1] = back(k)->hand[1];
        if (k > 0 && back(k)->at <= at) {
            const Reading *a = back(k), *b = back(k - 1);
            double part = (at - a->at) / (b->at - a->at);

            out[0] += (b->hand[0] - a->hand[0]) * part;
            out[1] += (b->hand[1] - a->hand[1]) * part;
        }
    }
    UNLOCK();
    return known;
}

double port_hand_newest(void) {
    double at;

    LOCK();
    at = count > 0 ? back(0)->at : -1.0;
    UNLOCK();
    return at;
}
