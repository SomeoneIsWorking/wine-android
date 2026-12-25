/* How many frames a device takes from a shared AAudio stream at a time, and whether it runs dry when a
 * client keeps only so many queued, as DirectSound does. Plays silence.
 *   audio-queue [frames kept queued ...] */
#include <aaudio/AAudio.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

enum { rate = 48000, period = 480 };

static double now( void )
{
    struct timespec t;
    clock_gettime( CLOCK_MONOTONIC, &t );
    return t.tv_sec + t.tv_nsec / 1e9;
}

static void run( int kept )
{
    static float silence[2 * 65536];
    AAudioStreamBuilder *builder;
    AAudioStream *stream;
    int64_t before = 0, step_max = 0, steps = 0, dry = 0;
    double start, last;
    double gap = 0;

    AAudio_createStreamBuilder( &builder );
    AAudioStreamBuilder_setSampleRate( builder, rate );
    AAudioStreamBuilder_setChannelCount( builder, 2 );
    AAudioStreamBuilder_setFormat( builder, AAUDIO_FORMAT_PCM_FLOAT );
    AAudioStreamBuilder_setUsage( builder, AAUDIO_USAGE_GAME );
    if (AAudioStreamBuilder_openStream( builder, &stream )) { puts( "no stream" ); return; }
    AAudioStream_setBufferSizeInFrames( stream, period * 3 );
    int size = AAudioStream_getBufferSizeInFrames( stream ), burst = AAudioStream_getFramesPerBurst( stream );
    AAudioStream_requestStart( stream );
    AAudioStream_write( stream, silence, size, 0 );
    start = last = now();
    while (now() - start < 4)
    {
        int64_t read = AAudioStream_getFramesRead( stream ), queued = AAudioStream_getFramesWritten( stream ) - read;
        if (read != before)
        {
            if (read - before > step_max) step_max = read - before;
            if (now() - last > gap && steps) gap = now() - last;
            before = read; last = now(); ++steps;
        }
        if (queued <= 0) ++dry;
        if (queued < kept && queued < size)
            AAudioStream_write( stream, silence, (kept < size ? kept : size) - queued, 0 );
        usleep( 1000 * period * 1000 / rate );
    }
    printf( "kept %5d: burst %d, buffer %d of %d, largest step %lld frames, longest wait %.0f ms, %lld steps, empty at %lld looks, %d xruns, played %lld of %d\n",
            kept, burst, size, AAudioStream_getBufferCapacityInFrames( stream ), (long long)step_max, gap * 1000,
            (long long)steps, (long long)dry, AAudioStream_getXRunCount( stream ), (long long)before, rate * 4 );
    AAudioStream_close( stream );
    AAudioStreamBuilder_delete( builder );
}

int main( int argc, char **argv )
{
    if (argc < 2) run( 1536 );
    for (int i = 1; i < argc; i++) run( atoi( argv[i] ) );
    return 0;
}
