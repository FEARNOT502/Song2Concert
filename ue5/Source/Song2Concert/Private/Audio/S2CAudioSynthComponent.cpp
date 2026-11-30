#include "S2CAudioSynthComponent.h"
#include "S2CAudioRender.h"

#include "Misc/ScopeLock.h"

US2CAudioSynthComponent::US2CAudioSynthComponent(const FObjectInitializer& Initializer)
    : Super(Initializer)
{
    bAutoActivate = false;
    bAllowSpatialization = false;
    bIsUISound = true;
    bIsPreviewSound = false;
}

void US2CAudioSynthComponent::SetGenerator(TSharedPtr<S2CAudio::FGenerator> InGenerator)
{
    FScopeLock Lock(&GeneratorLock);
    Generator = MoveTemp(InGenerator);
}

bool US2CAudioSynthComponent::Init(int32& SampleRate)
{
    NumChannels = 2;
    PreferredBufferLength = S2CAudio::RenderFrames * NumChannels;
    SampleRate = S2CAudio::PlaybackRate;
    return true;
}

ISoundGeneratorPtr US2CAudioSynthComponent::CreateSoundGenerator(const FSoundGeneratorInitParams&)
{
    FScopeLock Lock(&GeneratorLock);
    return Generator;
}

void US2CSongSound::Setup(TSharedPtr<S2CAudio::FGenerator> InGenerator)
{
    {
        FScopeLock Lock(&GeneratorLock);
        Generator = MoveTemp(InGenerator);
    }
    // USynthSound::Init, for the song's renderer: stereo at the playback rate, its callback size, played silent too
    VirtualizationMode = EVirtualizationMode::PlayWhenSilent;
    NumChannels = 2;
    NumSamplesToGeneratePerCallback = S2CAudio::RenderFrames * 2;
    bCanProcessAsync = true;
    Duration = INDEFINITELY_LOOPING_DURATION;
    bLooping = true;
    SetSampleRate(S2CAudio::PlaybackRate);
}

ISoundGeneratorPtr US2CSongSound::CreateSoundGenerator(const FSoundGeneratorInitParams&)
{
    FScopeLock Lock(&GeneratorLock);
    return Generator;
}
