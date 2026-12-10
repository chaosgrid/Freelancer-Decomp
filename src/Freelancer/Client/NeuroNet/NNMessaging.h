// The NeuroNet voice queue: a short FIFO of voice lines ("insufficient credits", "incoming
// missile", "scanning cargo") played one after the other through the NNVoice profile.
//
// The same original source file also holds the mission message pop-up, CNNMissionMessage in
// NNMissionMessage.h / .cpp.
//
// Retail: freelancer.exe, Client\nn\NN_Messaging.cpp.

#pragma once

// The NeuroNet voice lines ("insufficient credits", "incoming missile", "scanning cargo", ...)
// all go through one short FIFO of capacity 4. Each entry is {message id, flag byte, playing
// ISoundSource*}. The head entry plays through the NNVoice profile; the per-frame tick drops
// the head when its source has finished and starts the next one.
//
// Callers of NNVoiceEnqueue and NNVoiceEnqueueByName are spread over the NeuroNet screens and
// the HUD. NNVoiceInit runs at the end of NNSystemInit (NNModal.cpp) and NNVoiceTick is called
// from CNNMainButton's update (NNMainButton.cpp).

// Looks up the NNVoice profile.
void NNVoiceInit();

// Drops the head once its source has finished, then starts the next one. The frame time it is
// passed is never read.
void NNVoiceTick(float unused);

// Queues msgID (ignored when already queued; a full queue of 4 logs "NN Message inbox
// overflow!" and drops it); the first entry starts at once. keyBit2 lands in bit 2 of the play
// key's flag byte.
void NNVoiceEnqueue(unsigned msgID, unsigned char keyBit2);

// NNVoiceEnqueue(CreateID(Name), 0).
void NNVoiceEnqueueByName(char const* name);
