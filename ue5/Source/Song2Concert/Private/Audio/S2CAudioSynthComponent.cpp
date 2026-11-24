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
