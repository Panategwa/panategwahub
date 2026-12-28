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
    Hurt
};

void AudioInit();
void AudioShutdown();
void AudioPlay(GameSound sound);
// master and effects are 0..1. The applied volume is master * effects.
void AudioSetVolumes(float master, float effects);
