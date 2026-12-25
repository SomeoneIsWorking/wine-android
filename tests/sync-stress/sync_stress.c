// Threads that hand each other events, semaphores and mutexes, with counts that only hold if no
// object is taken twice and no wake is lost: sync_stress.exe OUT [SECONDS]. Prints a line per part
// and "failures N"; a lost wake ends its part after 20 s as a failure. Built with -std=c17 -O2 -s
// by $LLVM_MINGW/{i686,x86_64}-w64-mingw32-clang.
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

#define THREADS 8
#define STUCK 20000

static FILE* gOut;
static LONG gFailures;
static volatile LONG gStop;
static DWORD gSeconds = 3;

static void check(BOOL good, const char* what) {
    if (!good) {
        InterlockedIncrement(&gFailures);
        fprintf(gOut, "  failed: %s (error %lu)\n", what, GetLastError());
        fflush(gOut);
    }
}

static void run(const char* name, LPTHREAD_START_ROUTINE thread, int count, void* data,
                volatile LONG* rounds) {
    HANDLE threads[THREADS * 2];
    *rounds = 0;
    gStop = 0;
    for (int i = 0; i < count; ++i) {
        threads[i] = CreateThread(NULL, 0, thread, (char*)data + i, 0, NULL);
    }
    Sleep(gSeconds * 1000);
    gStop = 1;
    check(WaitForMultipleObjects(count, threads, TRUE, STUCK + 5000) < WAIT_OBJECT_0 + (DWORD)count,
          name);
    for (int i = 0; i < count; ++i) {
        CloseHandle(threads[i]);
    }
    fprintf(gOut, "%-44s %ld rounds a second\n", name, *rounds / (LONG)gSeconds);
    fflush(gOut);
}

static char gBase[THREADS * 2];
static volatile LONG gRounds;

// Two threads per pair, each waking the other
static HANDLE gPing[THREADS][2];
static DWORD WINAPI pingPong(void* arg) {
    int me = (int)((char*)arg - gBase);
    HANDLE* pair = gPing[me / 2];
    int side = me & 1;
    if (!side) {
        SetEvent(pair[1]);
    }
    for (;;) {
        DWORD got = WaitForSingleObject(pair[side], gStop ? 100 : STUCK);
        if (got == WAIT_TIMEOUT) {
            check(gStop, "ping-pong lost a wake");
            return 0;
        }
        if (!side) {
            InterlockedIncrement(&gRounds);
        }
        SetEvent(pair[!side]);
        if (gStop) {
            return 0;
        }
    }
}

// Every thread produces one and takes one, by a wait for any of two semaphores
static HANDLE gSemaphores[2];
static volatile LONG gMade[2];
static volatile LONG gTaken[2];
static DWORD WINAPI semaphores(void* arg) {
    unsigned turn = (unsigned)((char*)arg - gBase);
    while (!gStop) {
        int which = (turn++ >> 1) & 1;
        InterlockedIncrement(&gMade[which]);
        ReleaseSemaphore(gSemaphores[which], 1, NULL);
        DWORD got = WaitForMultipleObjects(2, gSemaphores, FALSE, STUCK);
        if (got > WAIT_OBJECT_0 + 1) {
            check(FALSE, "semaphores lost a wake");
            return 0;
        }
        InterlockedIncrement(&gTaken[got - WAIT_OBJECT_0]);
        InterlockedIncrement(&gRounds);
    }
    return 0;
}

// Counters that only their mutex protects; every fourth turn takes both, by a wait for all
static HANDLE gMutexes[2];
static LONG gPlain[2];
static volatile LONG gAdded[2];
static DWORD WINAPI mutexes(void* arg) {
    unsigned turn = (unsigned)((char*)arg - gBase);
    while (!gStop) {
        BOOL both = !(++turn & 3);
        int which = turn & 1;
        DWORD got = both ? WaitForMultipleObjects(2, gMutexes, TRUE, STUCK)
                         : WaitForSingleObject(gMutexes[which], STUCK);
        if (got > WAIT_OBJECT_0 + 1) {
            check(FALSE, "mutexes lost a wake");
            return 0;
        }
        for (int i = 0; i < 2; ++i) {
            if (both || i == which) {
                ++gPlain[i];
                InterlockedIncrement(&gAdded[i]);
                check(ReleaseMutex(gMutexes[i]), "release of an owned mutex");
            }
        }
        InterlockedIncrement(&gRounds);
    }
    return 0;
}

// Workers wait for their own event, a shared one and the end, as a job system does; one thread
// hands out work
static HANDLE gWork[THREADS];
static HANDLE gShared;
static HANDLE gEnd;
static HANDLE gIdle;
static volatile LONG gGiven;
static volatile LONG gDone;
static DWORD WINAPI jobs(void* arg) {
    int me = (int)((char*)arg - gBase);
    if (me == 0) {
        while (!gStop) {
            for (int i = 1; i < THREADS; ++i) {
                InterlockedIncrement(&gGiven);
                SetEvent(gWork[i]);
            }
            for (int i = 1; i < THREADS; ++i) {
                if (WaitForSingleObject(gIdle, STUCK)) {
                    check(FALSE, "a job's end was lost");
                    SetEvent(gEnd);
                    return 0;
                }
            }
            InterlockedIncrement(&gRounds);
        }
        SetEvent(gEnd);
        return 0;
    }
    HANDLE handles[3] = {gWork[me], gShared, gEnd};
    for (;;) {
        DWORD got = WaitForMultipleObjects(3, handles, FALSE, STUCK);
        if (got == WAIT_OBJECT_0 + 2) {
            return 0;
        }
        if (got != WAIT_OBJECT_0) {
            check(FALSE, "a job was lost");
            return 0;
        }
        InterlockedIncrement(&gDone);
        ReleaseSemaphore(gIdle, 1, NULL);
    }
}

// All of three auto-reset events, or none
static HANDLE gAll[3];
static HANDLE gRefill;
static DWORD WINAPI waitAll(void* arg) {
    int me = (int)((char*)arg - gBase);
    while (!gStop) {
        if (me == 0) {
            for (int i = 0; i < 3; ++i) {
                SetEvent(gAll[i]);
            }
            if (WaitForSingleObject(gRefill, STUCK) && !gStop) {
                check(FALSE, "a wait for all was lost");
                return 0;
            }
        } else {
            DWORD got = WaitForMultipleObjects(3, gAll, TRUE, 50);
            if (got == WAIT_TIMEOUT) {
                continue;
            }
            for (int i = 0; i < 3; ++i) {
                check(WaitForSingleObject(gAll[i], 0) == WAIT_TIMEOUT,
                      "an event taken by a wait for all was still set");
            }
            InterlockedIncrement(&gRounds);
            SetEvent(gRefill);
        }
    }
    SetEvent(gRefill);
    return 0;
}

// APCs reach a thread in an alertable wait
static volatile LONG gApcs;
static void CALLBACK apc(ULONG_PTR data) {
    (void)data;
    InterlockedIncrement(&gApcs);
}
static DWORD WINAPI alertable(void* arg) {
    (void)arg;
    while (!gStop) {
        SleepEx(1000, TRUE);
        WaitForSingleObjectEx(gShared, 1000, TRUE);
    }
    return 0;
}

static DWORD WINAPI abandon(void* arg) {
    (void)arg;
    WaitForSingleObject(gMutexes[0], INFINITE);
    return 0;
}

int main(int argc, char** argv) {
    gOut = argc > 1 ? fopen(argv[1], "w") : stdout;
    if (!gOut) {
        return 1;
    }
    if (argc > 2) {
        gSeconds = (DWORD)atoi(argv[2]);
    }
    for (int i = 0; i < THREADS; ++i) {
        gPing[i][0] = CreateEventA(NULL, FALSE, FALSE, NULL);
        gPing[i][1] = CreateEventA(NULL, FALSE, FALSE, NULL);
        gWork[i] = CreateEventA(NULL, FALSE, FALSE, NULL);
    }
    for (int i = 0; i < 2; ++i) {
        gSemaphores[i] = CreateSemaphoreA(NULL, 0, 1000, NULL);
        gMutexes[i] = CreateMutexA(NULL, FALSE, NULL);
    }
    for (int i = 0; i < 3; ++i) {
        gAll[i] = CreateEventA(NULL, FALSE, FALSE, NULL);
    }
    gShared = CreateEventA(NULL, TRUE, FALSE, NULL);
    gEnd = CreateEventA(NULL, TRUE, FALSE, NULL);
    gRefill = CreateEventA(NULL, FALSE, FALSE, NULL);
    gIdle = CreateSemaphoreA(NULL, 0, 1000, NULL);

    run("one pair of threads, events", pingPong, 2, gBase, &gRounds);
    run("four pairs of threads, events", pingPong, 8, gBase, &gRounds);
    run("semaphores, any of two", semaphores, THREADS, gBase, &gRounds);
    LONG left[2];
    for (int i = 0; i < 2; ++i) {
        for (left[i] = 0; WaitForSingleObject(gSemaphores[i], 0) == WAIT_OBJECT_0; ++left[i]) {
        }
        check(gMade[i] == gTaken[i] + left[i], "every release of a semaphore was taken once");
    }
    run("mutexes, one or both", mutexes, THREADS, gBase, &gRounds);
    check(gPlain[0] == gAdded[0] && gPlain[1] == gAdded[1], "a mutex let one thread in at a time");
    run("jobs for seven threads", jobs, THREADS, gBase, &gRounds);
    check(gGiven == gDone, "every job was done once");
    run("all of three events", waitAll, 4, gBase, &gRounds);

    gStop = 0;
    HANDLE thread = CreateThread(NULL, 0, alertable, NULL, 0, NULL);
    LONG sent = 0;
    for (DWORD end = GetTickCount() + 1000; GetTickCount() < end; ++sent) {
        QueueUserAPC(apc, thread, 0);
        while (gApcs <= sent && GetTickCount() < end + STUCK) {
            SwitchToThread();
        }
    }
    gStop = 1;
    SetEvent(gShared);
    check(WaitForSingleObject(thread, STUCK) == WAIT_OBJECT_0, "the thread with APCs ended");
    check(gApcs == sent, "every APC ran once");
    fprintf(gOut, "%-44s %ld a second\n", "APCs in alertable waits", sent);

    thread = CreateThread(NULL, 0, abandon, NULL, 0, NULL);
    WaitForSingleObject(thread, STUCK);
    check(WaitForSingleObject(gMutexes[0], STUCK) == WAIT_ABANDONED,
          "a mutex of a thread that ended is abandoned");
    check(ReleaseMutex(gMutexes[0]), "release of an abandoned mutex");
    check(WaitForSingleObject(gMutexes[0], 0) == WAIT_OBJECT_0, "it is an ordinary one after that");
    LARGE_INTEGER from, to, frequency;
    QueryPerformanceFrequency(&frequency);
    ResetEvent(gShared);
    QueryPerformanceCounter(&from);
    check(WaitForSingleObject(gShared, 200) == WAIT_TIMEOUT, "a wait ends at its time");
    QueryPerformanceCounter(&to);
    double ms = (double)(to.QuadPart - from.QuadPart) * 1e3 / (double)frequency.QuadPart;
    check(ms > 198 && ms < 260, "and not much before or after");

    fprintf(gOut, "failures %ld\n", gFailures);
    return gFailures != 0;
}
