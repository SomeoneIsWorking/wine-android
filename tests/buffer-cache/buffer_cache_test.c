// Checks wineandroid's buffer cache as Android's Vulkan loader uses it: a swapchain dequeues every
// buffer of its queue at once, so each must keep its own id until the queue's slots run out.
#include <stdio.h>

#include "buffer_cache.h"

enum { kLoaderBuffers = 7 };

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("FAIL: %s\n", what);
        ++failures;
    }
}

int main(void) {
    static char buffers[BUFFER_CACHE_SIZE + 1];
    struct buffer_cache cache;
    int ids[BUFFER_CACHE_SIZE + 1];
    void *evicted;
    int is_new;

    buffer_cache_init(&cache);
    for (int i = 0; i < kLoaderBuffers; ++i) {
        ids[i] = buffer_cache_register(&cache, &buffers[i], &is_new, &evicted);
        check(is_new && !evicted, "a swapchain's buffer is new and evicts nothing");
    }
    for (int i = 0; i < kLoaderBuffers; ++i) {
        for (int j = 0; j < i; ++j) {
            check(ids[i] != ids[j], "a swapchain's buffers have distinct ids");
        }
        check(buffer_cache_get(&cache, ids[i]) == &buffers[i], "an id finds its buffer");
    }
    check(buffer_cache_register(&cache, &buffers[3], &is_new, &evicted) == ids[3] && !is_new && !evicted,
          "a buffer dequeued again keeps its id");

    for (int i = kLoaderBuffers; i < BUFFER_CACHE_SIZE; ++i) {
        ids[i] = buffer_cache_register(&cache, &buffers[i], &is_new, &evicted);
        check(!evicted, "the queue's slot count fits without eviction");
    }
    ids[BUFFER_CACHE_SIZE] = buffer_cache_register(&cache, &buffers[BUFFER_CACHE_SIZE], &is_new, &evicted);
    check(evicted == &buffers[0] && ids[BUFFER_CACHE_SIZE] == ids[0],
          "a full cache gives the least recently used buffer's slot");
    check(buffer_cache_get(&cache, -1) == NULL && buffer_cache_get(&cache, BUFFER_CACHE_SIZE) == NULL,
          "an id out of range finds nothing");

    printf("%s: %d failures\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
