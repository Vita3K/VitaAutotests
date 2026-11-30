// The audio input calls that the vitasdk header lacks, with the stubs the SceAudioIn library has
#pragma once

int sceAudioInInputWithInputDeviceState(int port, void *dest, int *state);
int sceAudioInGetInput(void);
// The header types these two with one byte enums, so they are declared again under other names to
// pass full width values
int audioin_select_input(int select) __asm__("sceAudioInSelectInput");
int audioin_set_mute(int mode) __asm__("sceAudioInSetMute");
int sceAudioInSetMicGain(int port, int gain);
int sceAudioInGetMicGain(int port);
