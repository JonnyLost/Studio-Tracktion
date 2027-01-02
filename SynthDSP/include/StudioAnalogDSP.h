#ifndef STUDIO_ANALOG_DSP_H
#define STUDIO_ANALOG_DSP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Studio Analog: original virtual-analog DSP, no third-party synth library.
 * Every public function returns immediately and never calls macOS APIs.
 * Only sa_render() may run on the render thread.
 * sa_note_on/off/all_notes_off and sa_set_parameter are lock-free control
 * calls (single MIDI producer). Patch submissions are single-control-thread
 * operations; the audio callback only reads committed immutable snapshots.
 */
typedef struct SASynth SASynth;

/* Stable node IDs for the initial modular voice graph. */
#define SA_NODE_OSC1       0
#define SA_NODE_OSC2       1
#define SA_NODE_NOISE      2
#define SA_NODE_MIXER      3
#define SA_NODE_FILTER_ENV 4
#define SA_NODE_LFO        5
#define SA_NODE_FILTER     6
#define SA_NODE_AMP_ENV    7
#define SA_NODE_VCA        8
#define SA_NODE_OUTPUT     9

#define SA_WAVE_SINE       0
#define SA_WAVE_TRIANGLE   1
#define SA_WAVE_SAW        2
#define SA_WAVE_PULSE      3

/* Values are floats. Waveform parameters are integral values 0...3. */
#define SA_PARAM_OSC1_WAVE        0
#define SA_PARAM_OSC2_WAVE        1
#define SA_PARAM_OSC1_LEVEL       2
#define SA_PARAM_OSC2_LEVEL       3
#define SA_PARAM_NOISE_LEVEL      4
#define SA_PARAM_OSC2_SEMITONES   5
#define SA_PARAM_CUTOFF_HZ        6
#define SA_PARAM_RESONANCE        7
#define SA_PARAM_FILTER_ENV_DEPTH 8
#define SA_PARAM_FILTER_ATTACK    9
#define SA_PARAM_FILTER_DECAY    10
#define SA_PARAM_FILTER_SUSTAIN  11
#define SA_PARAM_FILTER_RELEASE  12
#define SA_PARAM_AMP_ATTACK      13
#define SA_PARAM_AMP_DECAY       14
#define SA_PARAM_AMP_SUSTAIN     15
#define SA_PARAM_AMP_RELEASE     16
#define SA_PARAM_LFO_RATE        17
#define SA_PARAM_LFO_DEPTH       18
#define SA_PARAM_MASTER_GAIN     19
#define SA_PARAM_PULSE_WIDTH     20
#define SA_PARAM_BEND_RANGE      21  /* semitones, default 2 */
#define SA_PARAM_MOD_DEPTH       22  /* 0..1, default 0.5 */
#define SA_PARAM_MOD_TARGET      23  /* 0 vibrato, 1 filter */
#define SA_PARAM_VELOCITY_FILTER 24  /* 0..1, default 0 */
#define SA_PARAMETER_COUNT       25

/* Each connection terminates at a numbered input jack.
 * MIXER: audio inputs 0,1,2.
 * FILTER: audio input 0; control inputs 1 (envelope),2 (LFO).
 * VCA: audio input 0; control input 1 (amplitude envelope).
 * OUTPUT: audio input 0.
 * The compiler rejects incompatible port types, duplicates and cycles.
 */
typedef struct SARoute {
    uint8_t source;
    uint8_t destination;
    uint8_t destinationInput;
    float gain;
} SARoute;

SASynth *sa_create(double sampleRate, int32_t voices);
void sa_destroy(SASynth *synth);
/* Fixed preparation-only extensions. Call before rendering; normalized noise
 * cutoffs use 20..20000 Hz, with 0 HP / 1 LP bypass. Returns 0 on invalid input. */
int32_t sa_configure_source_stopped(SASynth *synth, float semitones, float noiseHP, float noiseLP);
int32_t sa_configure_noise_color_stopped(SASynth *synth, int32_t color);

/* Optional original wave spectra. Preparation builds octave-limited tables.
   Zero initialization selects the unchanged legacy voice. */
typedef struct SACharacter {
    float sync, phase, hold;
    int32_t fixedKey, tempoSync;
    float wave[16], additive[16], additiveGain, spread;
} SACharacter;
int32_t sa_configure_character_stopped(SASynth*, const SACharacter*);
/* Borrowed immutable mono PCM. The owner must outlive the voice engine. */
typedef struct SAZone {
    const float* samples;
    int32_t frames, loopStart, loopEnd, root, loKey, hiKey, loVel, hiVel;
    double rate, tune;
    float gain, grainSeconds;
} SAZone;
int32_t sa_configure_zones_stopped(SASynth*, const SAZone*, int32_t count);
void sa_render_tempo(SASynth*, float*, float*, int32_t frames, double bpm);

int32_t sa_set_parameter(SASynth *synth, int32_t parameter, float value);
float sa_get_parameter(const SASynth *synth, int32_t parameter);

/* Immediate notes are delivered at the next render block boundary.
 * MIDI commands use a bounded single-producer/single-consumer queue.
 * A return of 0 means the queue was full or the arguments were invalid.
 */
int32_t sa_note_on(SASynth *synth, uint8_t note, uint8_t velocity);
int32_t sa_note_off(SASynth *synth, uint8_t note);
/* High-priority panic is accepted even if the MIDI queue is full. It
 * clears queued and pending events and stops voices at the next buffer. */
int32_t sa_all_notes_off(SASynth *synth);

/* Bounded single-producer MIDI input (status includes channel 0..15).
 * Supports 0x8n note off, 0x9n note on, 0xBn CC1/64/120/123 and 0xEn
 * 14-bit pitch wheel. Unsupported status/invalid data returns 0.
 * frameOffset is relative to the START OF THE NEXT sa_render invocation,
 * and may extend across subsequent render calls (0..65535 frames).
 * Send events before the intended buffer starts. A producer arriving late
 * will necessarily miss that callback; the host must schedule ahead.
 */
int32_t sa_midi_event(SASynth *synth, uint8_t status,
                      uint8_t data1, uint8_t data2, uint32_t frameOffset);

/* Immediately stop and clear all voices, controllers, and queued MIDI.
 * Must be invoked only with rendering stopped. Do not call from the UI
 * while the audio engine is running.
 */
void sa_reset_midi_stopped(SASynth *synth);

/* Called with already allocated, non-overlapping planar output buffers.
 * No allocations, locks, logging, or graph compilation occur in render.
 */
void sa_render(SASynth *synth, float *left, float *right, int32_t frames);

/* Sequenced MIDI for playback: absolute frames relative to the FIRST synth
 * render buffer following sa_sequence_start(). This is distinct from the
 * immediate live MIDI queue. The host prepares all track events in advance,
 * sorted by sampleFrame. Valid message types: 8x/9x/Bx (CC1/64/120/123)/Ex.
 * A complete immutable timeline is swapped at a render boundary; no file I/O,
 * memory allocation or sorting occurs on the real-time thread.
 * 1 = accepted, 0 = invalid, too many or already playing without a
 * stop request, -1 = previous timeline pending render acknowledgment.
 * The first version supports up to 65536 events per Studio Analog track.
 */
typedef struct SAScheduledMIDI {
    uint64_t sampleFrame;
    uint8_t status;
    uint8_t data1;
    uint8_t data2;
} SAScheduledMIDI;

int32_t sa_sequence_load(SASynth *synth, const SAScheduledMIDI *events, size_t count);
int32_t sa_sequence_start(SASynth *synth);
void sa_sequence_stop(SASynth *synth);


/* Compiles and publishes a complete, immutable graph snapshot OFF the audio
 * thread. It switches at the next render-block boundary (not mid-block).
 *  1 = accepted; 0 = invalid; -1 = prior swap not yet acknowledged.
 * Failed submissions preserve the previously published graph. A single
 * control thread must serialize submissions. No memory allocations/locks on
 * the audio thread. Do not destroy SASynth until rendering is stopped.
 */
int32_t sa_submit_patch(SASynth *synth, const SARoute *routes, size_t count);

/* Backward-compatible alias for sa_submit_patch; the old direct mutation
 * contract was unsafe during rendering and is no longer used. */
int32_t sa_load_patch(SASynth *synth, const SARoute *routes, size_t count);

/* Audio-owner diagnostics; no allocation, locks or voice mutation. Fixed bytes exclude dynamic storage. */
uint32_t sa_active_voices(const SASynth*);
uint64_t sa_fixed_bytes(void);

/* Opt-in deterministic reset of free-running clocks/noise and smoothing. Legacy reset is unchanged. */
void sa_reset_deterministic_stopped(SASynth*);

#ifdef __cplusplus
}
#endif
#endif
