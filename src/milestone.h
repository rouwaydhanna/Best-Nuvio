// TIME MARKS: a named stamp, with the millisecond at which it happened.
//
// It exists because "it's too slow" cannot be answered by looking at the screen. The
// FPS report gives the cost of a FRAME; what was missing was the cost of a
// JOURNEY — from startup until the home has content, from the key press until the text settles,
// from "Reproduzir" until the video starts. They are tens of seconds spread across
// different threads, and none of them shows up in a frame number.
//
// The output goes to /tmp/nuvio-marcos.txt because on the device the standard output of the
// app launched by applicationManager goes nowhere that can be
// read — the same reason that already made /tmp/nuvio-fps.txt exist.
//
// Cheap on purpose: one fprintf per event, and there are a few dozen per session.
// Do not instrument per frame with this.
#ifndef NV_MILESTONE_H
#define NV_MILESTONE_H

// Stamps `nome` with the ms elapsed since milestone_start(). Safe to call
// from any thread.
void milestone(const char *name_str);

// Resets the clock and restarts the file. Called once, at the start of main.
void milestone_start(void);

#endif
