#include "Show/S2CSyncProbe.h"

#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Song2Concert.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
	// QPC in seconds, without the offset FPlatformTime::Seconds() adds; WASAPI stamps packets on the same counter
	double QpcSeconds() { return double(FPlatformTime::Cycles64()) * FPlatformTime::GetSecondsPerCycle64(); }

#if PLATFORM_WINDOWS
	class FWasapiProbe final : public S2C::FSyncProbe, public FRunnable
	{
	public:
		explicit FWasapiProbe(const FString& InDir) : Dir(InDir)
		{
			IFileManager::Get().MakeDirectory(*Dir, true);
			Frames.Reserve(60 * 200);
			Thread.Reset(FRunnableThread::Create(this, TEXT("S2CSyncProbe"), 0, TPri_AboveNormal));
		}
		~FWasapiProbe() override { Finish(); }

		void Frame(double LightSongSeconds, double LeadSeconds, bool bPlaying) override
		{
			Frames.Add({ QpcSeconds(), LightSongSeconds, LeadSeconds, bPlaying });
		}

		void Finish() override
		{
			if (bFinished) return;
			bFinished = true;
			bStop = true;
			if (Thread) Thread->WaitForCompletion();
			Thread.Reset();
			// mono float32 samples; packet stamps (first sample index of the packet, its QPC seconds)
			FFileHelper::SaveArrayToFile(TArrayView<const uint8>(reinterpret_cast<const uint8*>(Mono.GetData()), Mono.Num() * sizeof(float)), *(Dir / TEXT("loopback.f32")));
			FString Json = FString::Printf(TEXT("{\"rate\": %d, \"channels\": %d, \"format\": \"%s\", \"error\": \"%s\", \"stamps\": ["),
				Rate, Channels, *Format, *Error);
			for (int32 i = 0; i < Stamps.Num(); ++i) Json += FString::Printf(TEXT("%s[%lld, %.7f]"), i ? TEXT(",") : TEXT(""), Stamps[i].Key, Stamps[i].Value);
			Json += TEXT("]}");
			FFileHelper::SaveStringToFile(Json, *(Dir / TEXT("loopback.json")));
			FString Csv = TEXT("qpc_s,song_s,lead_s,playing\n");
			for (const FFrame& F : Frames) Csv += FString::Printf(TEXT("%.7f,%.6f,%.6f,%d\n"), F.Qpc, F.Song, F.Lead, F.bPlaying ? 1 : 0);
			FFileHelper::SaveStringToFile(Csv, *(Dir / TEXT("frames.csv")));
			UE_LOG(LogSong2Concert, Log, TEXT("SyncProbe: %d frames, %.1f s of loopback at %d Hz (%s) -> %s %s"), Frames.Num(),
				Rate > 0 ? Mono.Num() / double(Rate) : 0.0, Rate, *Format, *Dir, *Error);
		}

		uint32 Run() override
		{
			HRESULT Hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
			const bool bCom = SUCCEEDED(Hr);
			IMMDeviceEnumerator* Enum = nullptr;
			IMMDevice* Device = nullptr;
			IAudioClient* Client = nullptr;
			IAudioCaptureClient* Capture = nullptr;
			WAVEFORMATEX* Mix = nullptr;
			auto Fail = [this](const TCHAR* What, HRESULT H) { Error = FString::Printf(TEXT("%s failed 0x%08x"), What, uint32(H)); };
			if (FAILED(Hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&Enum))) Fail(TEXT("enumerator"), Hr);
			else if (FAILED(Hr = Enum->GetDefaultAudioEndpoint(eRender, eConsole, &Device))) Fail(TEXT("default endpoint"), Hr);
			else if (FAILED(Hr = Device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&Client))) Fail(TEXT("activate"), Hr);
			else if (FAILED(Hr = Client->GetMixFormat(&Mix))) Fail(TEXT("mix format"), Hr);
			else if (FAILED(Hr = Client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 10000000, 0, Mix, nullptr))) Fail(TEXT("initialize"), Hr);
			else if (FAILED(Hr = Client->GetService(__uuidof(IAudioCaptureClient), (void**)&Capture))) Fail(TEXT("capture client"), Hr);
			else if (FAILED(Hr = Client->Start())) Fail(TEXT("start"), Hr);
			else
			{
				Rate = int32(Mix->nSamplesPerSec);
				Channels = Mix->nChannels;
				bool bFloat = Mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
				if (Mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
				{
					bFloat = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(Mix)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
				}
				const int32 Bits = Mix->wBitsPerSample;
				Format = FString::Printf(TEXT("%s%d"), bFloat ? TEXT("f") : TEXT("i"), Bits);
				Mono.Reserve(Rate * 240);
				while (!bStop)
				{
					FPlatformProcess::Sleep(.004f);
					UINT32 Packet = 0;
					while (SUCCEEDED(Capture->GetNextPacketSize(&Packet)) && Packet > 0)
					{
						BYTE* Data = nullptr;
						UINT32 N = 0;
						DWORD Flags = 0;
						UINT64 DevPos = 0, Qpc = 0;
						if (FAILED(Capture->GetBuffer(&Data, &N, &Flags, &DevPos, &Qpc))) break;
						Stamps.Add({ int64(Mono.Num()), double(Qpc) * 1e-7 });   // 100 ns units of the performance counter
						for (UINT32 f = 0; f < N; ++f)
						{
							float S = 0.f;
							if (!(Flags & AUDCLNT_BUFFERFLAGS_SILENT))
							{
								for (int32 c = 0; c < Channels; ++c)
								{
									const BYTE* P = Data + (size_t(f) * Channels + c) * (Bits / 8);
									S += bFloat ? *reinterpret_cast<const float*>(P)
										: Bits == 16 ? *reinterpret_cast<const int16*>(P) / 32768.f
										: Bits == 32 ? float(*reinterpret_cast<const int32*>(P) / 2147483648.0) : 0.f;
								}
								S /= Channels;
							}
							Mono.Add(S);
						}
						Capture->ReleaseBuffer(N);
					}
				}
				Client->Stop();
			}
			if (Mix) CoTaskMemFree(Mix);
			if (Capture) Capture->Release();
			if (Client) Client->Release();
			if (Device) Device->Release();
			if (Enum) Enum->Release();
			if (bCom) CoUninitialize();
			return 0;
		}

	private:
		struct FFrame { double Qpc, Song, Lead; bool bPlaying; };
		FString Dir, Format, Error;
		TArray<FFrame> Frames;
		TArray<float> Mono;
		TArray<TPair<int64, double>> Stamps;
		int32 Rate = 0, Channels = 0;
		TUniquePtr<FRunnableThread> Thread;
		std::atomic<bool> bStop{ false };
		bool bFinished = false;
	};
#endif
}

TUniquePtr<S2C::FSyncProbe> S2C::FSyncProbe::Start(const FString& Directory)
{
#if PLATFORM_WINDOWS
	return MakeUnique<FWasapiProbe>(Directory);
#else
	return nullptr;
#endif
}
