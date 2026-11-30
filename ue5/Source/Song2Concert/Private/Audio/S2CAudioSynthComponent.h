#pragma once

#include "Components/SynthComponent.h"
#include "Sound/SoundWaveProcedural.h"
#include "S2CAudioSynthComponent.generated.h"

namespace S2CAudio { class FGenerator; }

UCLASS()
class US2CAudioSynthComponent : public USynthComponent
{
    GENERATED_BODY()
public:
    US2CAudioSynthComponent(const FObjectInitializer& Initializer);
    void SetGenerator(TSharedPtr<S2CAudio::FGenerator> InGenerator);
protected:
    bool Init(int32& SampleRate) override;
    ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& InParams) override;
private:
    FCriticalSection GeneratorLock;
    TSharedPtr<S2CAudio::FGenerator> Generator;
};

/** The song as a sound of its own (USynthSound's way, without a synth component): played on an audio component that
 *  outlives a map change, so the venue picker changes the room while the song goes on (the web's way). */
UCLASS()
class US2CSongSound : public USoundWaveProcedural
{
    GENERATED_BODY()
public:
    void Setup(TSharedPtr<S2CAudio::FGenerator> InGenerator);
    ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& InParams) override;
    Audio::EAudioMixerStreamDataFormat::Type GetGeneratedPCMDataFormat() const override { return Audio::EAudioMixerStreamDataFormat::Float; }
private:
    FCriticalSection GeneratorLock;
    TSharedPtr<S2CAudio::FGenerator> Generator;
};
