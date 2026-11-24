#pragma once

#include "Components/SynthComponent.h"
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
