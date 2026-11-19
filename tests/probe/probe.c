// x86 probe: proves Wine ran translated x86 code (CPU vendor, SSE math, threads).
#include <intrin.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

static DWORD WINAPI worker(LPVOID arg) {
    double *out = arg;
    double sum = 0.0;
    for (int i = 1; i <= 1000000; ++i) {
        sum += sqrt((double)i);
    }
    *out = sum;
    return 0;
}

int main(void) {
    int regs[4];
    char vendor[13] = {0};
    __cpuid(regs, 0);
    memcpy(vendor, &regs[1], 4);
    memcpy(vendor + 4, &regs[3], 4);
    memcpy(vendor + 8, &regs[2], 4);
    double results[4] = {0};
    HANDLE threads[4];
    for (int i = 0; i < 4; ++i) {
        threads[i] = CreateThread(NULL, 0, worker, &results[i], 0, NULL);
    }
    WaitForMultipleObjects(4, threads, TRUE, INFINITE);
    SYSTEM_INFO info;
    GetNativeSystemInfo(&info);
    printf("probe: sizeof(void*)=%zu vendor=%s arch=%u cpus=%lu sum=%.3f\n", sizeof(void *), vendor,
           info.wProcessorArchitecture, info.dwNumberOfProcessors, results[0] + results[3]);
    return results[0] == results[3] ? 0 : 1;
}
