#pragma once

// Sound effects for XenoTerra. Every sound is generated in code (small sine
// and noise tones), so the game needs no audio files.
enum class GameSound
{
    Click,
    Pickup,
    Craft,
    Place,
    Break,
    Chop,
    Chat,
    Step,
    Jump,
    Land,
    Deny,
    Join,
    Leave,
    Drink,
    Eat,
    Hurt,
    Heartbeat
};

void AudioInit();
void AudioShutdown();
void AudioPlay(GameSound sound);
// Low-health heartbeat. strength is 0..1 and sets volume and pitch.
// The caller plays it once per beat, on the same beat as the screen pulse.
void AudioPlayHeartbeat(float strength);
// master and effects are 0..1. The applied volume is master * effects.
void AudioSetVolumes(float master, float effects);
