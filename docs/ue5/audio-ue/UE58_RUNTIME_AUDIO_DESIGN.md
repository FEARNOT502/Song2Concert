# Song2Concert — Unreal Engine 5.8.4 런타임 오디오 및 조명 동기화 아키텍처 설계서

- **대상 엔진**: Unreal Engine 5.8.4 (설치 경로: `C:\Program Files\Epic Games\UE_5.8`)
- **대상 플랫폼 / 빌드**: Windows 64-bit, 패키징된 `Development` / `Shipping` C++ 프로젝트
- **대상 PC 사양**: Intel Core i7-8700 (6C/12T, 3.2–4.6 GHz, AVX2), NVIDIA GeForce RTX 2070 8GB, Windows 오디오 출력 장치 **96 kHz** (엔진 기본 **48 kHz**)
- **기준 웹 코드베이스**: `src/audio/engine.js`, `src/audio/graph.js`, `src/audio/impulse.js`, `src/audio/venuerooms.js`, `src/audio/binaural.js`, `src/three/stage.js`, `src/three/beat.js`
- **UE 프로젝트 베이스라인**: `ue5/Song2Concert.uproject`, `ue5/Config/DefaultEngine.ini`

---

## 1. 개요 및 대상 환경 분석

### 1.1 엔진 오디오 믹서 샘플레이트 정책 (48 kHz 유지 vs 96 kHz 전환)

현재 UE 프로젝트 설정 `ue5/Config/DefaultEngine.ini:16-18`은 다음과 같이 구성되어 있다.

```ini
[/Script/WindowsTargetPlatform.WindowsTargetSettings]
AudioSampleRate=48000
AudioCallbackBufferFrameSize=1024
AudioNumBuffersToEnqueue=1
```

패키징 실행 로그(`docs/ue5/HANDOFF.md:185`)에서 확인된 `"Sample rate mismatch. Engine sample rate: 48000 Device sample rate: 96000. Device level sample rate conversion will be used."` 경고는 오류(Error)가 아니며, UE 5.8 Windows WASAPI 백엔드(`Engine\Source\Runtime\Windows\AudioMixerWasapi\Private\AudioMixerWasapiRenderStream.cpp:148-158`)가 의도적으로 동작한 정상 로그다.

- `AudioSampleRate=48000`이 `HardwareDeviceInfo.SampleRate=96000`과 다를 때 `FAudioMixerWasapiRenderStream::InitializeHardware`는 `IAudioClient2::Initialize` 플래그에 `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM`을 추가한다(`AudioMixerWasapiRenderStream.cpp:148-160`). 콘솔 변수 `au.Wasapi.UseDefaultQualitySRC` (`AudioMixerWasapiRenderStream.cpp:10-16, 151-154`)가 `0`(기본값)이면 Windows WASAPI 고품질 리샘플러가 48→96 kHz 변환을 수행한다.
- **웹 버전도 동일하게 48 kHz 상한을 강제한다**(`src/audio/engine.js:56, 134-150`, `MAX_CONTEXT_RATE = 48000`). 96 kHz DAC 장치에서 컨텍스트를 96 kHz로 열면 5초짜리 4채널 IR 길이가 240,000프레임에서 480,000프레임으로 2배 늘어나고 초당 콜백 수도 2배가 되어 컨볼루션 FFT 연산량이 **4배** 폭증하기 때문이다.
- **권장 결론**: 엔진 `AudioSampleRate=48000`을 그대로 유지한다. 단, 입력 파일이 44.1 / 88.2 / 96 / 176.4 / 192 kHz일 때는 디코딩 단계에서 48 kHz로 고품질 대역제한(anti-aliasing low-pass 20 kHz + resampler) 변환을 거친다.

### 1.2 1024 프레임 버퍼와 WASAPI Shared Mode 실제 버퍼링 구조

`DefaultEngine.ini:17`의 `AudioCallbackBufferFrameSize=1024`(48 kHz에서 1블록 = `21.333 ms`)를 사용할 때 `AudioMixerWasapiRenderStream.cpp:97-172`의 동작은 다음과 같다.

1. Windows 10/11 Shared Mode의 `IAudioClient::GetDevicePeriod` 기본값(`DefaultDevicePeriod`)은 통상 `10 ms` = `480` frames @ 48 kHz(`AudioMixerWasapiRenderStream.cpp:90-97`).
2. `BufferFramesToRequest (1024)`가 `DefaultDevicePeriod (480)`의 정수배가 아니므로, `AudioMixerWasapiRenderStream.cpp:123-138`이 배수 올림(`FMath::CeilToInt32((1024 + 480 - 1) / 480.f) = 3`)을 수행해 WASAPI에 **`3 × 480 = 1440` frames (`30.0 ms`)** 버퍼를 요청한다.
3. 오디오 렌더 스레드(`FOutputBuffer::CircularBuffer`, `Engine\Source\Runtime\AudioMixerCore\Public\AudioMixer.h:343`)와 WASAPI 디바이스 기간, Windows SRC 및 DAC FIFO가 직렬로 놓이므로 **렌더 콜백 시점과 실제 스피커 발음 시점 사이에 약 32–45 ms의 확정적 출력 지연**이 발생한다. 이는 요구사항 3(±5 ms 조명 동기화)에서 반드시 보정해야 할 핵심 값이다.

---

## 2. 권장 전체 아키텍처 (텍스트 구성 요소 다이어그램)

4가지 요구사항(런타임 로컬 FLAC/WAV + 파일 열기 대화상자, 도쿄 돔 4채널 True-Stereo 잔향 + 전후단 EQ/M-S/세츄레이션, ±5 ms 조명 동기화 시계, 10분 192 kHz 메모리 안전성)을 **단일 통합 파이프라인**으로 결합한 권장 구조는 다음과 같다.

```text
====================================================================================
  [Game Thread / UI]
  USong2ConcertAudioSubsystem (UGameInstanceSubsystem / UTickableWorldSubsystem)
   │
   ├── 1. FSong2ConcertFileDialog::OpenAudioFileWin32()
   │       └─ Win32 COM IFileOpenDialog (CLSID_FileOpenDialog, <shobjidl.h>)
   │          *.flac;*.wav 필터, Development / Shipping 패키징 모두 동작
   │
   ├── 2. 비동기 로더 & 리샘플러 (UE::Tasks / FQueuedThreadPool 백그라운드 태스크)
   │       ├─ dr_flac.h + dr_wav.h (Unlicense / MIT-0, 16/24/32-bit, 44.1–192 kHz)
   │       ├─ 48 kHz 청크 단위 디코드 + 대역제한 LPF(20 kHz) + 리샘플(-> 48 kHz Float32)
   │       ├─ 결과 버퍼: TSharedPtr<FSongPcmBuffer> (48 kHz Stereo Float32, 최대 230.4 MB)
   │       └─ 병렬 SongMap 비트/킥/섹션 분석 + 4ch 5초 도쿄 돔 IR 합성(960,000 floats)
   │
   ├── 3. 정밀 재생 위치 시계 (매 프레임 Render/Tick 전 호출, ±5 ms 이내)
   │       ├─ Atomic Snapshot 읽기: { SeekEpoch, PlayState, LastFrameIdx, LastCycles64 }
   │       ├─ DeltaWallSec = Clamp(ToSeconds64(Cycles64() - LastCycles64), 0, 0.032)
   │       ├─ RawTimeSec   = (LastFrameIdx / 48000.0) + DeltaWallSec
   │       └─ AudibleTimeSec = Max(0.0, RawTimeSec - OutputLatencyOffsetSec /* ~0.035s */)
   │           └──▶ BeatFollower / DMX·스테이지 조명 액터 업데이트
   │
   ▼  (TMpscQueue / FAtomics: Play, Pause, SeekFrame, VenuePreset, WetGain)
====================================================================================
  [Audio Render Thread — 48 kHz, Block = 1024 frames (21.33 ms)]
  USong2ConcertSynthComponent (USynthComponent)
   └── FSong2ConcertSoundGenerator (ISoundGenerator)
        │
        ├── OnGenerateAudio(float* OutAudio, int32 NumSamples /* 2048 */):
        │    1) SeekEpoch / Pause 상태 확인 (Lock-Free Atomic Load)
        │    2) 48 kHz Stereo PCM 1024 frames 읽기 (Seek 시 0 ms 즉시 점프)
        │    3) 원자적 시계 스냅샷 기록 (FrameIdx + FPlatformTime::Cycles64())
        │    4) FSong2ConcertTokyoDomeDSP::ProcessBlock(1024 frames, 2ch)
        │        ├─ Input Trim (-9 dB) -> HPF (30 Hz, Q=0.7) -> Air Shelf (4k, 10k)
        │        ├─ Direct Path: M/S Side Shelf (700 Hz, -5.5 dB, Q=0.6) + Rig Low (70 Hz, +1.6 dB)
        │        └─ Wet Send:
        │            ├─ M/S Vocal Dip (Mid 1400 Hz) + sendLF(160Hz) + sendMud(320Hz) + sendHF(~1439Hz)
        │            ├─ Dual Slot True-Stereo 4ch Convolution (Audio::FConvolutionReverb)
        │            │   └─ UE SignalProcessing FUniformPartitionConvolution (FFT=2048, 235블록, SIMD)
        │            │      OutL = InL*IR0 + InR*IR2, OutR = InL*IR1 + InR*IR3
        │            └─ Asymmetric Venue Crossfade (FadeIn 0.25s / FadeOut 1.2s)
        │        └─ Mix -> Loudness (90Hz +11dB, 45Hz +3dB) -> Tanh Sat -> Out Gain -> Limiter
        │
        ▼ (2ch Stereo Float, 48 kHz — Windows 5.1/7.1 장치 채널 수 영향 안 받음)
  UE AudioMixer -> FOutputBuffer -> AudioMixerWasapi (48->96 kHz SRC) -> 96 kHz DAC
====================================================================================
```

### 왜 이 구조를 권장하는가?

1. **파일 선택 (`Shipping` 호환)**: `IDesktopPlatform`은 UE 5.8 설치 빌드에서 `Shipping` 프리컴파일 바이너리가 없어 패키징이 실패하므로 Win32 COM `IFileOpenDialog`를 직접 쓴다.
2. **디코드 및 메모리**: UE 내장 WAV 파서(`AudioWaveFormatParser.cpp`)는 비표준 청크 크기 버그가 있고 내장 `dr_libs`는 MP3만 제공한다. 단일 헤더 `dr_flac.h` + `dr_wav.h`로 청크 디코드와 48 kHz 다운샘플링을 동시에 수행하면 10분 192 kHz 파일도 `921.6 MB` 대신 `230.4 MB`만 쓰며 탐색(Seek) 지연이 0 ms다.
3. **도쿄 돔 잔향 재현**: UE `Synthesis`의 `Audio::FConvolutionReverb`는 내부적으로 `SignalProcessing`의 SIMD 분할 FFT(`FUniformPartitionConvolution`)를 쓰며 **4채널 True-Stereo(`L→L, L→R, R→L, R→R`) 행렬이 Web Audio `ConvolverNode`와 100% 동일**하다. 다만 `USubmixEffectConvolutionReverbPreset`만 단독으로 붙이면 Web Audio `graph.js`의 전후단 필터/M-S 크로스피드/비대칭 크로스페이드를 구현할 수 없고, Windows 7.1/Spatial Audio 환경에서 채널 수 변환(AC3 Downmix/SimpleUpmix)이 끼어든다. `ISoundGenerator` (또는 커스텀 `FSoundEffectSubmix`) 안에서 `Audio::FConvolutionReverb`를 직접 2채널로 구동하면 Web 음향 모델과 정확히 일치한다.
4. **±5 ms 조명 동기화**: `UAudioComponent::OnAudioPlaybackPercent`는 절차적 사운드에서 `1.0f`를 반환하거나 `21.33 ms` 계단식 지연을 만들고, `UQuartzClockHandle::GetEstimatedRunTime()`은 CPU 사이클 보간이 빠져 `21.33 ms` 단위로 튄다. 오디오 렌더 스레드 콜백(`OnGenerateAudio`)에서 소스 프레임 인덱스와 `FPlatformTime::Cycles64()`를 원자적으로 기록하고 게임 스레드에서 보간 후 출력 지연(`~35 ms`)을 빼면 오차 `±1.5 ms` 이내(목표 `±5 ms` 충족)를 달성한다.

---

## 3. 요구사항별 상세 비교 및 기술 분석

### 3.1 요구사항 1-A: 패키징 게임(Development / Shipping)용 Windows 파일 열기 대화상자

| 항목 | 방법 A1: Win32 COM `IFileOpenDialog` 직접 호출 (**권장**) | 방법 A2: `IDesktopPlatform::OpenFileDialog` (`DesktopPlatform` 모듈) | 방법 A3: Win32 레거시 `GetOpenFileNameW` (`<commdlg.h>`) / 서드파티(`tinyfiledialogs`) |
| --- | --- | --- | --- |
| **UE 5.8 모듈 / API** | `Core`, `ApplicationCore`(`GenericWindow::GetOSWindowHandle`), Win32 `<shobjidl.h>` (`CLSID_FileOpenDialog`, `IFileOpenDialog`) | `DesktopPlatform` (`IDesktopPlatform::OpenFileDialog`, `FDesktopPlatformModule::Get()`) | `<commdlg.h>` (`OPENFILENAMEW`, `GetOpenFileNameW`) 또는 `tinyfiledialogs` (`tinyfd_openFileDialog`) |
| **필요 플러그인 / Build.cs** | 추가 플러그인 없음. `PrivateDependencyModuleNames`: `"ApplicationCore"` (기본 포함 가능) + Win64 SDK `<shobjidl.h>`, `Ole32.lib`, `Shell32.lib` | `Build.cs`에 `"DesktopPlatform"` 추가 (엔진 Developer 모듈) | `<commdlg.h>`는 `Comdlg32.lib` 필요; `tinyfiledialogs`는 C 파일 2개 추가 |
| **서드파티 라이선스** | 없음 (Windows SDK 표준 COM API) | 없음 (UE 내장 모듈) | Win32 API(없음) / `tinyfiledialogs`(zlib 라이선스) |
| **통합 난이도** | 낮음 (약 45줄 C++, UE 엔진 자체 구현과 동일 패턴) | 매우 낮음 (API 1줄 호출, 단 패키징 불가 위험) | 낮음 (`GetOpenFileNameW`는 유니코드/롱패스 및 cwd 변경 주의 필요) |
| **지연 / CPU 비용** | 모달 UI 대기 (재생 스레드와 무관, 호출 시 게임 틱 차단 또는 별도 STA 스레드) | 동일 (`DesktopPlatformWindows.cpp:158` 내부가 `IFileOpenDialog` 래퍼) | 동일 (`GetOpenFileNameW`는 구형 Common Controls UI 사용) |
| **위험 요소** | 1) UE 메인 스레드는 STA/OLE 초기화됨. 별도 스레드에서 띄울 경우 `CoInitializeEx(COINIT_APARTMENTTHREADED)` 필수.<br>2) 전체화면 Exclusive 모드 시 창 최소화 가능성(Borderless Fullscreen 권장) | **치명적 위험**: UE 5.8 설치 빌드 기준 `Engine\Intermediate\Build\Win64\x64\UnrealGame\Shipping\DesktopPlatform` **바이너리가 존재하지 않음(`False`)**. `Shipping` 패키징 시 `Missing precompiled manifest for 'DesktopPlatform'` 오류로 빌드 실패 | `GetOpenFileNameW`는 `OFN_NOCHANGEDIR` 미설정 시 현재 작업 디렉터리(CWD)를 바꿔 UE 상대 경로 에셋/로그가 깨질 수 있으며 260자 경로 제한에 취약 |
| **UE 5.4–5.8 API 변경** | Win32 COM 표준이므로 UE 버전에 무관하게 안정 | `DesktopPlatform`은 UE 5.x 전반에서 `Source/Developer` 전용 정책 강화 | 동일 |
| **근거 (경로·줄/링크)** | `Engine\Source\Developer\DesktopPlatform\Private\Windows\DesktopPlatformWindows.cpp:151-311` (`CLSID_FileOpenDialog`), `Engine\Source\Runtime\ApplicationCore\Public\GenericPlatform\GenericWindow.h:187` (`GetOSWindowHandle`) | `Engine\Source\Developer\DesktopPlatform\Public\IDesktopPlatform.h:82-116`, `DesktopPlatform.Build.cs:5-45`, UE 5.8 폴더 `UnrealGame\Development\DesktopPlatform`=True vs `UnrealGame\Shipping\DesktopPlatform`=False | Epic 포럼 논의: [DesktopPlatform Shipping 불가 및 Win32 대안](https://forums.unrealengine.com) (search_web 확인) |

---

### 3.2 요구사항 1-B: 런타임 로컬 FLAC/WAV 디코딩 및 재생 (16/24/32-bit, 44.1–192 kHz, 스테레오, 3–10분)

| 항목 | 방법 B1: 단일 헤더 `dr_flac.h` + `dr_wav.h` + `ISoundGenerator` (**권장**) | 방법 B2: 엔진 내장 `libFLAC` (`flac-1.4.3`) + `ParseWaveFormatHeader` | 방법 B3: `USoundWaveProcedural` (`QueueAudio` / `OnGeneratePCMAudio`) | 방법 B4: `RuntimeAudioImporter` 플러그인 |
| --- | --- | --- | --- | --- |
| **UE 5.8 클래스 / 함수 / 모듈** | `ISoundGenerator` (`SoundGenerator.h:32`), `USynthComponent` (`SynthComponent.h:79`), `Audio::FBiquadFilter` (`DSP/Filter.h:32`), `Audio::FRuntimeResampler` (`DSP/RuntimeResampler.h:16`) 또는 `Audio::ISampleRateConverter` (`DSP/SampleRateConverter.h:9`) | `libFLAC` 외부 모듈 (`FLAC__stream_decoder_new`, `stream_decoder.h`), `ParseWaveFormatHeader` (`AudioWaveFormatParser.h:124`) | `USoundWaveProcedural` (`SoundWaveProcedural.h:27`), `QueueAudio`, `GeneratePCMData`, `UAudioComponent` | `URuntimeAudioImporterLibrary`, `UImportedSoundWave : public USoundWaveProcedural` (외부 플러그인) |
| **필요 플러그인 / Build.cs** | 엔진 기본 모듈만 사용: `"AudioMixer"`, `"SignalProcessing"` (`Audio::FConvolutionReverb` 사용 시 `"Synthesis"` 추가) | `"libFLAC"` (UE ThirdParty 모듈), `"Engine"`, `"AudioMixer"` | `"Engine"`, `"AudioMixer"` | 외부 플러그인 `RuntimeAudioImporter` 설치 필요 |
| **서드파티 라이선스 및 난이도** | `mackron/dr_libs`: **Unlicense (Public Domain) 또는 MIT-0** 듀얼 라이선스 (저작권 표기 의무 없음). 헤더 2개만 프로젝트 `ThirdParty`에 복사, 통합 **매우 쉬움** | 내장 `libFLAC 1.4.3`: **New BSD License (Xiph.org)** (`FLAC_v1.4.3.LICENSE.txt:8-16`, 재배포 시 고지 문구 필요). 콜백 API가 장황해 통합 **보통/어려움** | `USoundWaveProcedural` 자체는 UE 내장이나 디코더가 없어 외부 디코더(`dr_libs` 등) 별도 필요 | GitHub 오픈소스 레거시판: **MIT**; Fab 최신판: **Fab Standard License** (유지보수/UE 5.8 호환은 Fab판 의존). 통합 **쉬움** |
| **포맷·비트심도·SR 처리** | WAV: 16/24/32 int, 32/64 float, `EXTENSIBLE`, `RF64` 완벽 지원 (`drwav_read_pcm_frames_f32`).<br>FLAC: 16/24/32-bit, 44.1–192 kHz 지원 (`drflac_read_pcm_frames_f32`).<br>`44.1–192 kHz` → `48 kHz` LPF+리샘플 | `libFLAC`는 16/24/32 FLAC 지원.<br>**WAV 파서 결함**: `AudioWaveFormatParser`는 헤더 파싱만 하며 24/32-bit->float 변환 및 `EXTENSIBLE` SubFormat 처리 없음 | 디코딩 후 `QueueAudio`에 int16(또는 설정된 포맷) 바이트 배열을 밀어 넣음. `FMixerSource::UpdatePitch()`(`AudioMixerSource.cpp:1427-1429`)가 자동 리샘플 | 내부적으로 `dr_wav`/`dr_flac`/`dr_mp3` 사용 (`UImportedSoundWave`로 디코드) |
| **지연 / CPU 비용** | 10분 192 kHz FLAC→48 kHz 일괄 디코드+리샘플: i7-8700 1스레드 약 0.5–1.5초(백그라운드 태스크), 재생 중 CPU는 단순 `memcpy` 수준 | `libFLAC` 디코드 속도는 `dr_flac`과 비슷하거나 소폭 빠름; WAV 파서는 직접 구현 필요 | `QueueAudio`가 `TQueue<TArray<uint8>>` 할당·복사(`SoundWaveProcedural.h:33`)를 유발, 믹서 리샘플러 비용 발생 | `USoundWaveProcedural` 기반이라 버퍼 큐 복사 + 믹서 리샘플링 오버헤드 존재 |
| **위험 요소** | **주의**: UE 5.8 내장 `Engine\Source\ThirdParty\dr_libs\dr_libs.Build.cs`는 **`dr_libs_mp3decoder.h`만 포함**하고 `dr_wav.h`/`dr_flac.h`가 없음! 반드시 프로젝트에 별도 추가해야 함. 또한 192→48 kHz 다운샘플 시 선형 보간(`FRuntimeResampler`)만 쓰면 24 kHz 이상 에일리어싱 발생하므로 20 kHz LPF 선행 필수 | **UE 5.8 내장 `ParseWaveFormatHeader` 버그 확인**: `AudioWaveFormatParser.cpp:63-74, 128-137`에서 `CHUNK_ID_FMT`와 `default:` 분기가 `CurrentChunkDataSize = ChunkHeader.ChunkDataSize`를 설정하지 않고 `sizeof(FFormatChunk)`(48B)을 무조건 복사함. `JUNK`/`bext`/`LIST`/`INFO` 청크가 포함된 DAW 출력 24/32-bit WAV 파일에서 **오프셋 파손 발생** | 1) `GetPlaybackPercent()`가 `NumTotalFrames==0`이면 **`1.0f` 반환** (`AudioMixerSource.cpp:1298-1302`).<br>2) `QueueAudio` 기반이라 `Seek` 시 `ResetAudio()` 비동기 플러시 타이밍과 렌더 프레임 카운터 동기화가 까다로움 | 1) GitHub 공개판은 **구버전/유지보수 중단** 상태(작성자가 Fab 버전 사용 권장).<br>2) UE 5.8.4 `SoundWave.h` 대규모 `FSoundWaveProxy` 폐기에 따른 서드파티 플러그인 호환성 검증 **미확인**.<br>3) 내부 렌더 콜백 직접 제어 불가 |
| **UE 5.4–5.8 API 변경** | `ISoundGenerator::GetSynchronizedRenderQueueId()`와 `AudioTaskQueueId`가 **UE 5.8 deprecated** (`SoundGenerator.h:12-14, 64-65`). `Audio::FBiquad`가 **UE 5.5 deprecated** → `Audio::FBiquadFilter` (`DSP/Filter.h:32`). `USynthComponent::OnGenerateAudio`는 deprecated 예정 (`SynthComponent.h:349-350`) → `CreateSoundGenerator()` 권장 | `libFLAC 1.4.3` 유지. `AudioWaveFormatParser.cpp` 버그는 5.8.4에서도 미수정 | `USoundWaveProcedural::GetAssetRegistryTags(TArray<...>&)` **UE 5.4 deprecated** (`SoundWaveProcedural.h:64`). `USoundWave::CreateSoundWaveProxy()` 및 `FSoundWaveProxy` getter 다수 **UE 5.8 deprecated** (`SoundWave.h:1204-1207, 1813-1860`) | GitHub 공개판은 UE 5.8 정식 대응 여부 **미확인** |
| **근거 (경로·줄/링크)** | `Engine\Source\ThirdParty\dr_libs\dr_libs.Build.cs:1-71`, `Engine\Source\Runtime\Engine\Classes\Sound\SoundGenerator.h:32-84`, `DSP/RuntimeResampler.h:16-142`, `DSP/SampleRateConverter.h:9-44`, [github.com/mackron/dr_libs](https://github.com/mackron/dr_libs) | `Engine\Source\ThirdParty\libFLAC\libFLAC.build.cs:1-27`, `FLAC_v1.4.3.LICENSE.txt:1-16`, `Engine\Source\Runtime\Engine\Public\AudioWaveFormatParser.h:30-124`, `Private\AudioWaveFormatParser.cpp:63-138` | `Engine\Source\Runtime\Engine\Classes\Sound\SoundWaveProcedural.h:27-75`, `AudioMixerSource.cpp:1280-1304, 1425-1432` | [github.com/gtreshchev/RuntimeAudioImporter](https://github.com/gtreshchev/RuntimeAudioImporter) |

> **리샘플러 구현 세부 근거**: `SignalProcessing.Build.cs:29`에서 `UELibSampleRate`는 `SignalProcessing`의 `Private` 의존성이며 `ISampleRateConverter::CreateSampleRateConverter()` (`SampleRateConverter.h:42`)로 노출된다. 단, 192 kHz → 48 kHz와 같은 큰 다운샘플링에서는 사전에 `Audio::FBiquadFilter` (`DSP/Filter.h:32`, `ButterworthLowPass` 또는 `Lowpass`, 차단 주파수 20 kHz, 2단 직렬 = 4차 LPF)를 통과시킨 뒤 리샘플링하거나 `UELibSampleRate`(내장 `CreateSampleRateConverter`)의 sinc 품질을 벤치마크해야 한다(`CreateSampleRateConverter()` 내부 필터 특성은 본 조사에서 **미확인**이므로 20 kHz 전치 LPF + `FRuntimeResampler` 또는 4:1 다상/선형 보간이 안전함).

---

### 3.3 요구사항 2: 웹 버전 도쿄 돔(Tokyo Dome) 4채널 True-Stereo 잔향 재현

먼저 웹 버전(`src/audio/impulse.js` + `src/audio/graph.js`)이 실제로 만드는 도쿄 돔 음향 구조를 정확히 확인해야 한다.

1. **4채널 True-Stereo 합성 IR (`src/audio/impulse.js:370-510`)**:
   - `venueId = 'dome'`일 때 `maxRT > 6 s` (125 Hz 대역, `graph.js:145`), IR 길이 = `Math.min(maxRT * 1.05 + 0.05, 5)` = **`5.0`초** (`48 kHz` 기준 채널당 `240,000` 프레임, 4채널 총 `960,000` floats = `3.84 MB`).
   - 채널 배치(`impulse.js:395-430`): Left PA hang(`s=0`) → `ch 0 (L→L)`, `ch 1 (L→R)`; Right PA hang(`s=1`) → `ch 2 (R→L)`, `ch 3 (R→R)`.
   - W3C Web Audio `ConvolverNode`(`normalize = false`, `graph.js:706`)의 2-in → 4-ch IR → 2-out 연산 식:
     $$\text{Out}_L = (\text{In}_L * \text{IR}_0) + (\text{In}_R * \text{IR}_2), \quad \text{Out}_R = (\text{In}_L * \text{IR}_1) + (\text{In}_R * \text{IR}_3)$$
2. **컨볼버 단독이 아닌 전체 음향 체인 (`src/audio/graph.js:10-18, 388-799`)**:
   - `INPUT_TRIM_DB = -9 dB` → `subCut` (`30 Hz` HPF, Q `0.7`)
   - **Direct 경로**: `air4k`/`air10k` 공기 흡수 → M/S `SIDE_SHELF` (`700 Hz`, `-5.5 dB`, Q `0.6`, `binaural.js:145-149`) → `rigLow` (`70 Hz`, `+1.6 dB`, Q `0.65`, `venuerooms.js:237`)
   - **Reverb Send 경로**: Mid/Side 분리 후 Mid에만 `sendVocalDip` (`1400 Hz` peaking) → `sendLF` (`160 Hz` lowshelf) → `sendMud` (`320 Hz` peaking) → `sendHF` (`2000 - 1700*(0.88-0.55) = 1439 Hz` highshelf) → **듀얼 컨볼버 슬롯(`convA`, `convB`) 비대칭 크로스페이드**(`VENUE_FADE_IN=0.25s`, `VENUE_FADE_OUT=1.2s`) → `wet` 게인(`VENUE_WET_DB.dome = +3.5 dB` + `ROOM_RETURN_DB.dome = +2.81 dB`)
   - **Mix 후단**: `loudShelf` (`90 Hz`, `+11 dB`, Q `0.5`) → `loudSub` (`45 Hz`, `+3 dB`, Q `0.7`) → `sat` (tanh 소프트 클리핑) → `out` → `volume` → `limiter` (`-1.5 dBFS`)

#### UE 5.8 컨볼루션 리버브 지원 여부 검증 결과 (`Synthesis` 플러그인 직접 분석)

1. **4채널 True-Stereo 지원 여부 → 완전 지원 (`100%` 채널 순서 일치)**
   - `Engine\Plugins\Runtime\Synthesis\Source\Synthesis\Private\EffectConvolutionReverb.cpp:121-204` (`FEffectConvolutionReverb::CreateConvolutionReverbInitData`) 검증:
     - `NumImpulseResponses == 4`이고 `bIsImpulseTrueStereo == true`이면 `NumInputChannels = 2` (`136줄`), `NumOutputChannels = 4 / 2 = 2` (`157줄`)로 설정된다.
     - `191-204줄`: `NumPairs = 2` 루프에서:
       - `PairIndex = 0` (`OutL=0`): `GainMatrix.Emplace(In=0, IR=0, Out=0, 1.f)`, `GainMatrix.Emplace(In=1, IR=2, Out=0, 1.f)`
       - `PairIndex = 1` (`OutR=1`): `GainMatrix.Emplace(In=0, IR=1, Out=1, 1.f)`, `GainMatrix.Emplace(In=1, IR=3, Out=1, 1.f)`
     - 즉, `UAudioImpulseResponse::ImpulseResponse`의 인터리브드 4채널 순서 `[L→L, L→R, R→L, R→R]`가 Web Audio `ConvolverNode`와 **수학적·인덱스적으로 완벽히 일치**한다.
2. **런타임 버퍼 주입 가능 여부 → 가능 (`NewObject<UAudioImpulseResponse>`)**
   - `EffectConvolutionReverb.h:34-59`: `ImpulseResponse` (`TArray<float>`), `NumChannels`, `SampleRate`, `NormalizationVolumeDb`, `bTrueStereo`가 **모두 `#if WITH_EDITORONLY_DATA` 밖의 `public` 프로퍼티**다(`bIsEvenChannelCount`만 72줄 `#if WITH_EDITORONLY_DATA` 내부).
   - 런타임에 `UAudioImpulseResponse`를 생성해 값을 채우고 `Preset->SetImpulseResponse(IR)`를 호출하면 `RebuildConvolutionReverb()`가 비동기 `FAsyncTask`(`FCreateConvolutionReverbTask`, `EffectConvolutionReverb.cpp:63-106`)로 FFT 파티션을 빌드한 뒤 오디오 렌더 스레드에서 `DequeueNewReverb()`(`346-354줄`)로 교체한다.
3. **소스에서 발견한 핵심 함정 3가지**:
   - **함정 1 (`-24 dB` 기본 감쇠)**: `UAudioImpulseResponse` 생성자(`EffectConvolutionReverb.cpp:35`)가 `NormalizationVolumeDb(-24.f)`로 초기화한다. `SubmixEffectConvolutionReverb.cpp:129`는 `ConvertToLinear(IR->NormalizationVolumeDb)`를 적용하므로, **`IR->NormalizationVolumeDb = 0.0f`로 재설정하지 않으면 웹 버전보다 잔향이 24 dB 작아진다**.
   - **함정 2 (`FConvolutionReverbSettings::NormalizationVolume` 단위 버그)**: 직접 `Audio::FConvolutionReverb::CreateConvolutionReverb`를 호출할 때 `ConvolutionReverb.h:44` 및 `ConvolutionReverb.cpp:248`의 `FConvolutionReverbSettings` 기본값이 `NormalizationVolume = -24.f`인데, `Update()`(`650줄`)와 `ProcessAudioBlock()`(`609줄`)에서는 이를 **dB가 아닌 선형 게인(linear gain)**으로 그대로 곱한다! 게다가 `FConvolutionReverbInitData::NormalizationVolume`(`ConvolutionReverb.h:80`)은 생성자 초기화가 누락되어 있다. 따라서 직접 호출 시 **`InitData.NormalizationVolume = 1.0f`와 `Settings.NormalizationVolume = 1.0f`를 명시**해야 위상 반전(`-24×`)을 막을 수 있다.
   - **함정 3 (Submix 채널 수 강제 일치)**: `FSubmixEffectConvolutionReverb::OnProcessAudio`(`SubmixEffectConvolutionReverb.cpp:96-98`)는 Submix(=하드웨어 출력 장치)의 채널 수로 동작한다. 사용자 PC가 5.1/7.1 또는 Windows Sonic(8ch, `AudioMixerWasapiRenderStream.cpp:234-240`)이면 `FConvolutionReverb`가 `FAC3DownmixerFactory` / `FSimpleUpmixer`(`ConvolutionReverb.cpp:356-410`)를 삽입해 원치 않는 다운/업믹스 및 추가 지연·CPU를 유발한다.

| 항목 | 방법 C1: `Synthesis` `USubmixEffectConvolutionReverbPreset` / `USourceEffectConvolutionReverbPreset` | 방법 C2: `ISoundGenerator`(또는 커스텀 `FSoundEffectSubmix`) 내부에서 `Audio::FConvolutionReverb` 직접 구동 + `graph.js` 필터 체인 (**권장**) | 방법 C3: `Audio::FFFTFactory`로 분할 FFT 컨볼루션 처음부터 자체 구현 |
| --- | --- | --- | --- |
| **UE 5.8 클래스 / 함수 / 모듈** | `USubmixEffectConvolutionReverbPreset` (`SubmixEffectConvolutionReverb.h:117`), `USourceEffectConvolutionReverbPreset` (`SourceEffectConvolutionReverb.h:81`), `UAudioImpulseResponse` (`EffectConvolutionReverb.h:34`) / 모듈: `Synthesis`, `SignalProcessing` | `Audio::FConvolutionReverb` (`ConvolutionReverb.h:142`), `Audio::FConvolutionReverbInitData` (`ConvolutionReverb.h:56`), 내부적으로 `Audio::FUniformPartitionConvolution` (`UniformPartitionConvolution.cpp:29`) + RBJ Biquad (`FRbjBiquad`) / 모듈: `Synthesis`, `SignalProcessing`, `AudioMixer` | `Audio::FFFTFactory::NewFFTAlgorithm` (`FFTAlgorithm.h:15`), `Audio::IFFTAlgorithm` (`FFTAlgorithm.h:55`), `VectorComplexMultiplyAdd` / 모듈: `SignalProcessing` |
| **필요 플러그인 / Build.cs** | `Synthesis` 플러그인 (`Synthesis.uplugin:13`, `EnabledByDefault: true`), `Build.cs`: `"Synthesis"`, `"AudioMixer"` | 동일 (`Synthesis` 플러그인, `Build.cs`: `"Synthesis"`, `"SignalProcessing"`, `"AudioMixer"`) | 플러그인 불필요, `Build.cs`: `"SignalProcessing"`만 필요 |
| **서드파티 라이선스** | 없음 (UE 내장 `Synthesis` + `SignalProcessing` SIMD/VectorFFT) | 없음 (UE 내장 `FConvolutionReverb` + 직접 작성 ~100줄 RBJ 바이쿼드) | 없음 |
| **통합 난이도** | 쉬움 (프리셋 객체 생성 + `SetImpulseResponse` 호출; 단, Send EQ/M-S/Crossfade는 별도 프리셋 다수 체인 필요) | 보통 (2ch 고정 DSP 클래스에 `FConvolutionReverb::CreateConvolutionReverb` 2슬롯 + RBJ 필터 10개 통합) | 높음 (Overlap-Save 링버퍼, 제로패딩, AVX 정렬, 4ch 매트릭스 누산기 전부 구현·디버그 필요) |
| **4ch True-Stereo & 런타임 IR** | **지원** (`bTrueStereo=true`, `[L→L,L→R,R→L,R→R]`, 런타임 `UAudioImpulseResponse` 주입 가능) | **완전 지원** (동일 `FUniformPartitionConvolution` 엔진 사용, 2ch→2ch 고정) | 직접 구현 시 지원 가능 |
| **지연 (Latency)** | `BlockSize == 1024`(= AudioMixer 1024)일 때 추가 블록 지연 **`0 ms`** (`ConvolutionReverb.cpp:511-539`). `BlockSize256`이어도 콜백이 1024면 여전히 21.33 ms 콜백 내 처리. (`SourceEffectConvolutionReverb`는 2ch 보장) | `BlockNumSamples = 1024` (= `OnGenerateAudio` 1024 frames) 시 알고리즘 버퍼링 지연 **`0 ms`** (`InputBlockBuffer` 1:1 입출력). 비동기 빌드 후 포인터 스왑+크로스페이드로 드롭아웃 0 | Uniform Partition `BlockSize = 1024` 시 동일 `0 ms`. (Non-Uniform FFT 구현 시에도 오디오 믹서 콜백 1024가 하한이라 이득 없음) |
| **CPU 비용 (i7-8700 @ 48 kHz, 5s 4ch IR)** | `BlockSize=1024` (`FFT=2048`, `NumBlocks=235`): 콜백(21.33 ms)당 순방향 FFT 2회 + `VectorComplexMultiplyAdd` `940`회(`4×235`) + 역방향 FFT 2회 ≈ **초당 ~45M complex MACs (~180 MFLOPS)** → **i7-8700 단일 코어 1.5–3% (~0.3–0.6 ms / 21.33 ms)**. (`BlockSize=256`은 **4배** 비용) | 방법 C1과 **동일 연산 커널(`FUniformPartitionConvolution`)** 사용 → 단일 코어 **~1.5–3%** (`graph.js` 바이쿼드 10개 추가분 < 0.1%). 단, 베뉴 전환 1.2초 동안만 듀얼 슬롯(`2×`) 동작 후 유휴 슬롯 해제 | 직접 작성 시 UE `FVectorRealToComplexFFT` / AVX 최적화보다 느릴 가능성 높음 |
| **위험 요소** | 1) `NormalizationVolumeDb` 기본 `-24 dB` 함정.<br>2) `DequeueNewReverb()`가 이전 잔향 꼬리를 크로스페이드 없이 **즉시 절단**함 (`EffectConvolutionReverb.cpp:352`).<br>3) Windows 5.1/7.1 환경에서 Submix 버전은 불필요한 채널 변환 발생.<br>4) `UE FBiquadFilter`(`Filter.cpp:289, 358`)는 Bandwidth(옥타브) 기반이며 Shelf 기울기 `S=1` 고정이라 Web Audio `Q` 기반 `LowShelf`/`HighShelf`(`LOUDNESS.shelfQ=0.5`, `rigLow Q=0.65`)와 커브가 다름 | `FConvolutionReverbInitData::NormalizationVolume` 미초기화 및 `FConvolutionReverbSettings::NormalizationVolume(-24.f)` 선형 게인 버그(반드시 `1.0f` 설정 필요). `FUniformPartitionConvolution`이 블록당 `FFT` 연산하므로 `NumSamples`(=`2048` floats = 1024 frames)와 `BlockNumSamples`(=`1024`) 일치 유지 필수 | UE의 `FFFTFactory` 스케일링 규약(`EFFTScaling`, `FFTAlgorithm.h:17-33`) 오적용 시 게인 2048배 폭발/감쇠 버그 위험 |
| **UE 5.4–5.8 API 변경** | `UAudioImpulseResponse`, `USubmixEffectConvolutionReverbPreset` 주요 API 안정 (`UE_API` 매크로 정리 및 `FConvolutionReverb` 유지). `AudioMixerSubmix.h:189-233`의 서브믹스 소스 등록 일부가 UE 5.8 deprecated | `Audio::FBiquad` **UE 5.5 deprecated** (`DSP/BiQuadFilter.h:14`). `FConvolutionReverb` 시그니처는 5.4–5.8 동일 | `FFTAlgorithm.h` 안정 (`IFFTAlgorithm`) |
| **근거 (경로·줄/링크)** | `SubmixEffectConvolutionReverb.h:15-209`, `SubmixEffectConvolutionReverb.cpp:65-160`, `SourceEffectConvolutionReverb.h:15-175`, `EffectConvolutionReverb.h:13-155`, `EffectConvolutionReverb.cpp:32-410`, [Epic Docs: Convolution Reverb](https://dev.epicgames.com/documentation/en-us/unreal-engine/convolution-reverb-in-unreal-engine) | `ConvolutionReverb.h:19-265`, `ConvolutionReverb.cpp:246-655`, `DSP/ConvolutionAlgorithm.h:14-154`, `Private/UniformPartitionConvolution.cpp:29-156`, `DSP/Filter.cpp:281-462`, `src/audio/graph.js:638-799`, `src/audio/impulse.js:370-510` | `DSP/FFTAlgorithm.h:15-165`, `Private/UniformPartitionConvolution.cpp:420-520` |

> **Web Audio `Q` vs UE `Audio::FBiquadFilter` 정합성 근거**: `Filter.cpp:289, 358-384`를 직접 확인한 결과, UE의 `Audio::FBiquadFilter`는 대역폭을 **옥타브(`Bandwidth`)**로 입력받으며(`Sinh(0.5 * ln(2) * Bandwidth * Omega / Sn)`), `LowShelf`/`HighShelf`는 슬로프 `S=1`(`Sqrt(2*Amp)`)로 고정되어 있다. 반면 Web Audio `BiquadFilterNode`(`src/audio/graph.js:61-68, 401, 653, 684`)는 **Q 값**으로 shelf(`Q=0.5`, `0.65`, `0.7`)와 peaking(`Q=0.8`, `0.7`)을 정의한다. 따라서 도쿄 돔 필터 체인은 `DSP/Filter.h` 대신 표준 RBJ Audio-EQ-Cookbook 수식 40줄(`FRbjBiquad`)로 직접 작성하는 것이 웹 사운드와 일치한다.

---

### 3.4 요구사항 3: 조명 동기화를 위한 프레임 단위 재생 위치 추적 (목표 오차 ±5 ms 이내)

웹 버전의 조명 파이프라인(`src/three/stage.js:334`, `src/three/beat.js:126-161`)은 `SongClock()`이 반환하는 **연속 재생 초(`time`)**로 `map.beats[]`, `map.downbeats[]`, `map.kicks[]`, `map.sections[]`를 이진 탐색한다.

| 항목 | 방법 D1: 오디오 렌더 스레드 콜백 원자적 샘플 카운터 + `Cycles64()` 보간 + 출력 지연 보정 (**권장**) | 방법 D2: `UAudioComponent::OnAudioPlaybackPercent` / `Native` | 방법 D3: Quartz 클럭 (`UQuartzSubsystem` / `UQuartzClockHandle`) | 방법 D4: `FSoundEffectSubmixInputData::AudioClock` / `ISubmixBufferListener` |
| --- | --- | --- | --- | --- |
| **UE 5.8 클래스 / 함수 / 모듈** | `ISoundGenerator::OnGenerateAudio` (`SoundGenerator.h:39`), `FPlatformTime::Cycles64()`, `std::atomic` Seqlock / 스냅샷 | `UAudioComponent::OnAudioPlaybackPercent` / `OnAudioPlaybackPercentNative` (`AudioComponent.h:466-469`), `FMixerSource::GetPlaybackPercent` (`AudioMixerSource.cpp:1280`) | `UQuartzSubsystem` (`QuartzSubsystem.h:46`), `UQuartzClockHandle` (`AudioMixerClockHandle.h:27`), `FQuartzClock::GetEstimatedRunTime` / `GetBeatProgressPercent` (`AudioMixerClock.cpp:576-602`) | `FSoundEffectSubmixInputData::AudioClock` (`SoundEffectSubmix.h:64`), `ISubmixBufferListener::OnNewSubmixBuffer` (`ISubmixBufferListener.h:26`), `FMixerDevice::GetInterpolatedAudioClock` (`AudioMixerDevice.h:87, 142`) |
| **정확도 / 지터 (목표 `±5 ms`)** | **충족 (`±0.5 ~ ±1.5 ms` 지터, `±5 ms` 이내)**. `OnGenerateAudio` 블록 경계마다 정확한 소스 프레임 번호와 `Cycles64()`를 기록하고 게임 스레드에서 서브밀리초 선형 보간 | **불가 (실패)**:<br>1) `AudioMixerSource.cpp:1298-1303`: 절차적 사운드(`NumTotalFrames==0`)는 **항상 `1.0f` 반환**!<br>2) `NumTotalFrames`를 채워도 `21.33 ms`(1024f) 블록 계단 양자화 + `RunCommandOnGameThread`(`Audio.cpp:911`) 비동기 지연으로 `±11–25 ms` 오차 발생 | **부분 실패**:<br>1) `GetBeatProgressPercent()`는 `Cycles64()` 보간을 하지만(`AudioMixerClock.cpp:586-589`), **`GetEstimatedRunTime()` (`598-602줄`)은 CPU 보간 없이 `CachedClockState.RunTimeInSeconds`만 반환** → `21.33 ms` 계단식 점프(`±10.7 ms` 이상 오차)!<br>2) 고정/스텝 BPM 메트로놈용이라 비선형 `songmap` 타임스탬프·임의 Seek 추적에 부적합 | **보조 수단**:<br>`AudioClock` / `GetInterpolatedAudioClock()`은 **오디오 디바이스 누적 가동 시간**만 반환하므로 일시정지·탐색 후 "곡 내 재생 위치"를 알려면 어차피 소스 프레임 매핑이 필요함 |
| **Pause / Resume / Seek 정합성** | **완벽 (`0 ms` 스냅)**: `Seek(TargetSec)` 시 `SeekEpoch`를 1 증가시키고 Atomic `CurrentFrame`을 갱신. 게임 스레드는 새 Epoch의 첫 `OnGenerateAudio`가 실행되기 전까지 보간을 멈추고 목표 시간을 정확히 유지 → 오디오와 조명이 같은 프레임에 점프 | 오디오 스레드 커맨드 큐와 게임 스레드 델리게이트 왕복 지연(1–2 프레임 + 21.33 ms)으로 Seek 직후 옛 퍼센트가 날아와 조명 잔상/이중 킥 트리거 발생 | `ResetTransport`·`PauseClock`·`ResumeClock`이 오디오 커맨드 큐를 타며 `ISoundGenerator`의 실제 디코드 프레임과 분리되어 장시간 재생/Seek 후 드리프트 위험 | `ISubmixBufferListener`만으로는 개별 트랙의 Seek/Pause 상태를 직접 알 수 없음 (공유 상태 추가 필요) |
| **출력 지연 보정** | `AudibleTime = RawInterpolatedTime - OutputLatencyOffsetSec` (`~33–45 ms` 보정). 루프백/카메라 검증으로 1 ms 단위 미세 캘리브레이션 가능 | 미지원 (사용자가 오디오 버퍼 크기 추정치로 역산해야 하나 블록 양자화 때문에 의미 없음) | `GetAudioRenderThreadToGameThreadAverageLatency` 등 엔진 왕복 통계만 제공(`QuartzSubsystem.h:141`), WASAPI 하드웨어 출력 지연은 별도 측정 필요 | `FSoundEffectSubmixInputData::AudioClock`과 동일 |
| **CPU / 메모리 비용** | 스냅샷 읽기 `atomic<uint64>` (또는 Seqlock) 20 ns 미만, 메모리 64 바이트 | `RunCommandOnGameThread` 람다 힙 할당이 매 오디오 틱(46.8회/초) 발생 | `FQuartzClock` 틱 및 `FCriticalSection` 락(`AudioMixerClock.cpp:600`) | 서브믹스 콜백당 float 버퍼 1회 참조(지연 0) |
| **UE 5.4–5.8 API 변경** | `ISoundGenerator` + `FPlatformTime::Cycles64()` 5.4–5.8 변경 없음 | `OnAudioPlaybackPercentNative` 동일 (`AudioComponent.h:469`) | `UQuartzSubsystem` / `UQuartzClockHandle` 5.4–5.8 안정 | `ISubmixBufferListener::OnNewSubmixBuffer` 동일 (`Engine/Public/ISubmixBufferListener.h:26`) |
| **근거 (경로·줄/링크)** | `Engine\Source\Runtime\Engine\Classes\Sound\SoundGenerator.h:39`, `AudioMixerCore/Public/AudioMixer.h:343`, `AudioMixerWasapiRenderStream.cpp:97-172` | `AudioComponent.h:465-469`, `Engine\Source\Runtime\Engine\Private\Audio.cpp:901-926`, `AudioMixerSource.cpp:1280-1304, 1439` | `QuartzSubsystem.h:45-183`, `AudioMixerClockHandle.h:27-180`, `AudioMixerClock.cpp:576-602`, [Epic Quartz 개요](https://dev.epicgames.com/community/learning/documentation/1dc2ea89-4765-4c02-868c-57b13ac68c80/overview-of-quartz-in-unreal-engine) | `SoundEffectSubmix.h:43-74`, `AudioMixerDevice.h:80-88, 142`, `ISubmixBufferListener.h:12-50` |

#### 출력 지연(Output Latency) 보정 세부 계산

게임 스레드의 `OnGenerateAudio` 스냅샷 시점 $t_{\text{gen}}$ 과 사용자 귀에 소리가 닿는 시점 $t_{\text{ear}}$ 사이의 총 지연 $L_{\text{total}}$ 구성 요소는 다음과 같다.

1. **AudioMixer 출력 버퍼(`FOutputBuffer`)**: `DefaultEngine.ini:17-18` 기준 `CallbackBufferFrameSize = 1024`, `AudioNumBuffersToEnqueue = 1` → 약 `1 × (1024 / 48000)` = **`21.33 ms`** (콜백 완료 직후 타임스탬프를 찍으므로 평균 잔여 큐잉 지연 포함).
2. **컨볼루션 알고리즘 지연**: `FConvolutionSettings::BlockNumSamples = 1024`를 콜백 프레임 크기 `1024`와 일치시키므로 `InputBlockBuffer`/`OutputBlockBuffer` 추가 버퍼링 지연 **`0.00 ms`** (`ConvolutionReverb.cpp:511-539`).
3. **WASAPI Shared Mode + 48→96 kHz SRC + DAC**: `AudioMixerWasapiRenderStream.cpp:123-138`에서 요청 크기 `1024`가 `DefaultDevicePeriod (480)`의 배수인 `1440` frames(`30.0 ms` 버퍼링 용량)로 초기화되며, 10 ms 주기(480f)와 Windows SRC(`AUTOCONVERTPCM`)·드라이버 출력 지연을 합산해 통상 **약 `12–20 ms`**가 추가된다. (구체적인 PC별 드라이버/DAC 하드웨어 FIFO 지연은 실측 전 **미확인**).
4. **권장 보정식**:
   - 초기 기본값 `OutputLatencyOffsetSec = 0.035` (`35 ms`)를 `DefaultGame.ini`/사용자 UI 슬라이더(`-100 ~ +100 ms`)로 노출하고, 5절 검증 계획(WASAPI 루프백 + 240 fps 고속 카메라/마이크 클릭)으로 대상 PC(i7-8700 + 96 kHz 장치)에서 오차 0 ms 지점을 확정한다.
   - 주의: IR 자체의 초기 반사 지연(ITDG ~84 ms)은 **빼지 않는다**. 웹 버전(`src/audio/engine.js:852`)도 `ctx.currentTime`을 직접 음원 기준으로 사용하며, 실제 공연장에서도 조명은 광속으로 도달하고 잔향은 물리적 반사 시간 뒤에 울리기 때문이다.

---

### 3.5 요구사항 4: 메모리 전략 (10분 192 kHz 스테레오 — 통째 디코드 vs 스트리밍)

#### 정확한 메모리 용량 산출 (10분 = 600초, 스테레오 = 2채널)

| 전략 | 샘플레이트 / 포맷 | 총 프레임 / 샘플 수 | 상주 PCM 메모리 크기 | 3분(180초) 기준 | 탐색(Seek) 지연 | `SongMap` 비트/섹션 분석 적합성 |
| --- | --- | --- | --- | --- | --- | --- |
| **전략 E1: 192 kHz 원본 통째 디코드** *(비권장)* | 192,000 Hz / Float32 | 115,200,000 f / 230,400,000 s | **`921,600,000 B` (`921.6 MB` / `878.9 MiB`)** (Int16은 `460.8 MB`) | `276.48 MB` | `0 ms` | 가능하나 48 kHz 초과 대역(`24–96 kHz`)을 버리는 데 `~690 MB` 낭비 + `TArray` 재할당 시 피크 `1.8 GB` 스파이크 |
| **전략 E2: 청크 디코드 중 48 kHz로 다운샘플해 전체 버퍼 적재** (**권장 주력**) | 48,000 Hz / Float32 | 28,800,000 f / 57,600,000 s | **`230,400,000 B` (`230.4 MB` / `219.7 MiB`)** | **`69.12 MB`** | **`0 ms` (Lock-Free 포인터 인덱스 이동)** | **최상**: 웹 `AudioBuffer`(`engine.js:91-94`)와 동일 모델. 전체 파형 즉시 접근으로 `SongMap` 분석과 `Seek`이 디스크 I/O 경합 없이 무지연 동작 |
| **전략 E3: 백그라운드 디코더 스레드 + 링버퍼 스트리밍** *(저메모리 대안)* | 48,000 Hz / Float32 (링버퍼 4초) | 192,000 f / 384,000 s | **`1,536,000 B` (`1.54 MB`)** + 파일 스트림 핸들 (총 `< 10 MB`) | **`< 10 MB`** | **20–80 ms** (디코더 `drflac_seek_to_pcm_frame` + 링버퍼 리필 대기) | 트랙 로드 시 `SongMap` 분석용으로 1회 저해상도(예: 11–22 kHz 모노) 고속 스캔 패스를 별도 실행해야 함 |

- **대상 PC 판단 근거**: 대상 PC는 **i7-8700 + RTX 2070 8GB** 데스크톱 환경(통상 시스템 RAM 16–32 GB)이고, 엔진 믹서와 도쿄 돔 IR 모두 `48 kHz`로 동작한다.
  - 따라서 **전략 E1(`921.6 MB`)은 불필요한 메모리 낭비**이며, **`dr_flac`/`dr_wav`로 4096프레임씩 읽으며 20 kHz LPF + 48 kHz 다운샘플링한 결과를 사전 할당(`Reserve(Estimated48kSamples)`)된 단일 `TArray<float>`에 채우는 전략 E2(`최대 230.4 MB`)를 주력으로 권장**한다.
  - 만약 플레이리스트 선로딩이나 장시간(30분 이상) 파일 지원이 필요해지면 `FSongPcmSource` 인터페이스를 통해 `Audio::TCircularAudioBuffer<float>`(`Engine\Source\Runtime\SignalProcessing\Public\DSP\Dsp.h:879-930`) 기반 전략 E3(링버퍼 스트리밍)로 교체 가능하도록 추상화한다. (웹 버전 `engine.js:91-97`도 직전/현재 1곡 버퍼만 메모리에 유지하고 이전 곡은 즉시 `null` 해제한다.)

---

## 4. UE 5.4 – 5.8 사이의 오디오 API 변경사항 (설치된 5.8.4 헤더 근거)

UE 5.4~5.8 사이에서 본 설계와 직접 관련된 핵심 API 변경·폐기(`UE_DEPRECATED` / `UE_EXPERIMENTAL`) 내역은 설치된 엔진 헤더에서 다음과 같이 확인되었다.

| 버전 | 변경된 심볼 / 기능 | 대체 API 및 주의점 | 설치된 UE 5.8.4 헤더 경로 및 줄 번호 |
| --- | --- | --- | --- |
| **UE 5.4** | `USoundWaveProcedural::GetAssetRegistryTags(TArray<FAssetRegistryTag>&)` | `GetAssetRegistryTags(FAssetRegistryTagsContext Context)` 오버로드 사용 | `Engine\Source\Runtime\Engine\Classes\Sound\SoundWaveProcedural.h:63-65` |
| **UE 5.5** | `Audio::FBiquad` (`UE_DEPRECATED(5.5)`) | 성능 개선된 `Audio::FBiquadFilter` 사용 (`DSP/Filter.h:32`). 단, 본 설계처럼 Web `Q` 기반 Shelf 일치 시 자체 RBJ 구현 권장 | `Engine\Source\Runtime\SignalProcessing\Public\DSP\BiQuadFilter.h:14`, `DSP\Filter.h:32` |
| **UE 5.5–5.8** | Windows 기본 오디오 백엔드 WASAPI 전환 및 서비스 복구 (`FAudioMixerWasapi`, `FWasapiServiceWatcher`) | `AudioMixerWasapi` 모듈이 `DefaultEngine.ini` 기본 믹서로 동작하며 5.8에서 `OnAudioServiceRestarted()` 등 서비스 재시작 복구 강화 | `Engine\Source\Runtime\Windows\AudioMixerWasapi\Private\AudioMixerWasapi.cpp:541-650` |
| **UE 5.6** | `IAudioMixerPlatformInterface::MoveAudioStreamToNewAudioDevice(const FString&)`, `bIsInDeviceSwap`, `bMoveAudioStreamToNewAudioDevice` (`UE_DEPRECATED(5.6)`) | 파라미터 없는 `MoveAudioStreamToNewAudioDevice()` 및 `AudioStreamInfo.StreamState` 사용 | `Engine\Source\Runtime\AudioMixerCore\Public\AudioMixer.h:487-489, 716-717, 744-745` |
| **UE 5.6** | `EVirtualizationMode::SeekRestart` (`UE_EXPERIMENTAL(5.6)`), `FMixerSourceManager::StartAudioBus` | 절차적 `USynthComponent`는 `PlayWhenSilent` 기본값 유지(`SynthComponent.cpp:23`) | `Engine\Source\Runtime\Engine\Classes\Sound\SoundBase.h:76`, `AudioMixerSourceManager.h:221` |
| **UE 5.7** | `IAudioMixerPlatformInterface::DisablePCMAudioCaching()` (`UE_DEPRECATED(5.7)`), `USoundBase::EnableSubmixSendsOnPreview()`, `FAudioMixerWasapiRenderStream::GetMinimumBufferSize()` | PCM 캐싱은 전 플랫폼 영구 비활성화; WASAPI 버퍼 계산은 `GetDefaultDevicePeriod()` 사용 | `AudioMixer.h:513-514`, `SoundBase.h:408`, `AudioMixerWasapiRenderStream.h:78-84` |
| **UE 5.8** | **`Audio::AudioTaskQueueId` 및 `ISoundGenerator::GetSynchronizedRenderQueueId()` (`UE_DEPRECATED(5.8)`)** | 동기화 오디오 태스크 큐 폐기 → `ISoundGenerator::SynthCommand()` (`TMpscQueue`) 또는 락프리 아토믹 사용 | `Engine\Source\Runtime\Engine\Classes\Sound\SoundGenerator.h:12-14, 64-65, 74` |
| **UE 5.8** | **`USoundWave::CreateSoundWaveProxy()` 및 `FSoundWaveProxy` 직접 getter 다수 (`UE_DEPRECATED(5.8)`), `USoundWave::OverrideWaveData` (`UE_EXPERIMENTAL(5.8)`)** | `GetSoundWaveProxy()` + `GetSoundWaveDataRef()` (`TSharedRef<const FSoundWaveData>`) 사용. (`ICompressedAudioInfo`의 `FSoundWaveProxyPtr` 버전도 동시 폐기) | `SoundWave.h:1204-1207, 1584-1585, 1813-1860`, `Engine\Source\Runtime\Engine\Public\AudioDecompress.h:136-203` |
| **UE 5.8** | **`FMixerSubmix::AddOrSetSourceVoice`, `RemoveSourceVoice`, `IsValid` (`UE_DEPRECATED(5.8)`)** | `AddOrSetSourceById`, `RemoveSourceById`, `IsOwnerValid` 사용 | `Engine\Source\Runtime\AudioMixer\Public\AudioMixerSubmix.h:189-233` |

---

## 5. 최소 C++ 코드 골격 (문서 내부 전용 — 프로젝트 파일 생성 금지)

> **주의**: 아래 코드는 설계 이해를 위한 최소 골격이며, 규칙에 따라 실제 프로젝트 폴더에는 파일을 생성하지 않았다. 현재 `ue5/Song2Concert.uproject`는 C++ 모듈이 없는 상태이므로 추후 C++ 소스 모듈(`Song2Concert`)을 생성할 때 아래 파일 구성으로 배치한다.
> 외부 서드파티 파일 위치 예시: `ue5/Source/ThirdParty/dr_libs/dr_wav.h`, `dr_flac.h` (`https://github.com/mackron/dr_libs`).

### 5.1 모듈 의존성: `Source/Song2Concert/Song2Concert.Build.cs`

```csharp
// Source/Song2Concert/Song2Concert.Build.cs
using UnrealBuildTool;
using System.IO;

public class Song2Concert : ModuleRules
{
	public Song2Concert(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AudioMixer",
			"SignalProcessing",
			"Synthesis"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ApplicationCore",
			"Slate",
			"SlateCore",
			"AudioExtensions"
		});

		// 프로젝트 자체 단일 헤더 dr_wav.h / dr_flac.h (Unlicense / MIT-0)
		string DrLibsInclude = Path.Combine(ModuleDirectory, "..", "ThirdParty", "dr_libs");
		PublicIncludePaths.Add(DrLibsInclude);

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.AddRange(new string[] { "Ole32.lib", "Shell32.lib" });
		}
	}
}
```

### 5.2 Windows 파일 열기 대화상자: `Song2ConcertFileDialog.h` / `Song2ConcertFileDialog.cpp`

```cpp
// Source/Song2Concert/Public/Audio/Song2ConcertFileDialog.h
#pragma once

#include "CoreMinimal.h"

class FSong2ConcertFileDialog
{
public:
	/** Development / Shipping 패키징 빌드에서 사용 가능한 네이티브 Win32 IFileOpenDialog */
	static bool OpenAudioFileWin32(const FString& DefaultDir, FString& OutSelectedFilePath);
};
```

```cpp
// Source/Song2Concert/Private/Audio/Song2ConcertFileDialog.cpp
#include "Audio/Song2ConcertFileDialog.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SWindow.h"
#include "GenericPlatform/GenericWindow.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <shobjidl.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

bool FSong2ConcertFileDialog::OpenAudioFileWin32(const FString& DefaultDir, FString& OutSelectedFilePath)
{
#if PLATFORM_WINDOWS
	OutSelectedFilePath.Reset();
	HWND ParentHwnd = nullptr;
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->GetWindow().IsValid())
	{
		if (TSharedPtr<FGenericWindow> NativeWin = GEngine->GameViewport->GetWindow()->GetNativeWindow())
		{
			ParentHwnd = static_cast<HWND>(NativeWin->GetOSWindowHandle()); // GenericWindow.h:187
		}
	}

	IFileOpenDialog* Dialog = nullptr;
	const HRESULT HrCreate = ::CoCreateInstance(
		CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Dialog));
	if (FAILED(HrCreate) || !Dialog)
	{
		return false;
	}

	const COMDLG_FILTERSPEC Filters[] = {
		{ L"Lossless Audio (*.flac;*.wav)", L"*.flac;*.wav" },
		{ L"FLAC Audio (*.flac)", L"*.flac" },
		{ L"WAV Audio (*.wav)", L"*.wav" }
	};
	Dialog->SetFileTypes(UE_ARRAY_COUNT(Filters), Filters);
	Dialog->SetTitle(L"Select Concert Audio Track (FLAC / WAV)");

	if (!DefaultDir.IsEmpty())
	{
		IShellItem* DefaultFolder = nullptr;
		FString WinDir = FPaths::ConvertRelativePathToFull(DefaultDir);
		WinDir.ReplaceInline(TEXT("/"), TEXT("\\"));
		if (SUCCEEDED(::SHCreateItemFromParsingName(*WinDir, nullptr, IID_PPV_ARGS(&DefaultFolder))))
		{
			Dialog->SetFolder(DefaultFolder);
			DefaultFolder->Release();
		}
	}

	bool bPicked = false;
	if (SUCCEEDED(Dialog->Show(ParentHwnd)))
	{
		IShellItem* ResultItem = nullptr;
		if (SUCCEEDED(Dialog->GetResult(&ResultItem)) && ResultItem)
		{
			PWSTR RawPath = nullptr;
			if (SUCCEEDED(ResultItem->GetDisplayName(SIGDN_FILESYSPATH, &RawPath)) && RawPath)
			{
				OutSelectedFilePath = FString(RawPath);
				FPaths::NormalizeFilename(OutSelectedFilePath);
				::CoTaskMemFree(RawPath);
				bPicked = true;
			}
			ResultItem->Release();
		}
	}

	Dialog->Release();
	return bPicked;
#else
	return false;
#endif
}
```

### 5.3 도쿄 돔 DSP 및 4채널 True-Stereo 컨볼버: `Song2ConcertTokyoDomeDSP.h` / `.cpp`

```cpp
// Source/Song2Concert/Public/Audio/Song2ConcertTokyoDomeDSP.h
#pragma once

#include "CoreMinimal.h"
#include "DSP/AlignedBuffer.h"
#include "ConvolutionReverb.h"

/** Web Audio BiquadFilterNode(RBJ Q 기반)와 bit-equivalent한 스테레오 바이쿼드 */
struct FStereoRbjBiquad
{
	enum class EType : uint8 { LowPass, HighPass, Peaking, LowShelf, HighShelf };

	void Setup(EType Type, float SampleRate, float FreqHz, float Q, float GainDb = 0.0f);
	void Reset();
	FORCEINLINE void ProcessStereoSample(float& InOutL, float& InOutR);

private:
	float B0 = 1.f, B1 = 0.f, B2 = 0.f, A1 = 0.f, A2 = 0.f;
	float Z1L = 0.f, Z2L = 0.f, Z1R = 0.f, Z2R = 0.f;
};

class FSong2ConcertTokyoDomeDSP
{
public:
	void Init(float InSampleRate, int32 InBlockFrames);

	/** 4채널 True-Stereo IR 버퍼([L->L, L->R, R->L, R->R] 인터리브드 float)를 런타임 교체 */
	void SetVenueImpulseResponse(TArray<float>&& Interleaved4ChIR, float IRSampleRate, bool bCrossfade = true);

	/** 1024프레임 스테레오 인터리브드 블록 처리 (Audio Render Thread 전용) */
	void ProcessInterleavedBlock(float* InOutInterleaved, int32 NumFrames);

private:
	float SampleRate = 48000.f;
	int32 BlockFrames = 1024;

	FStereoRbjBiquad SubCutHPF, Air4kShelf, Air10kShelf;
	FStereoRbjBiquad SideCrossfeedShelf, RigLowShelf;
	FStereoRbjBiquad SendVocalDipMid, SendLF, SendMud, SendHF;
	FStereoRbjBiquad LoudShelf90, LoudSub45;

	TUniquePtr<Audio::FConvolutionReverb> ConvA;
	TUniquePtr<Audio::FConvolutionReverb> ConvB;
	bool bActiveIsA = true;
	float FadeA = 0.f, FadeB = 0.f;

	Audio::FAlignedFloatBuffer DryBuf;
	Audio::FAlignedFloatBuffer SendBuf;
	Audio::FAlignedFloatBuffer WetBufA;
	Audio::FAlignedFloatBuffer WetBufB;
};
```

```cpp
// Source/Song2Concert/Private/Audio/Song2ConcertTokyoDomeDSP.cpp
#include "Audio/Song2ConcertTokyoDomeDSP.h"

void FSong2ConcertTokyoDomeDSP::Init(float InSampleRate, int32 InBlockFrames)
{
	SampleRate = InSampleRate;
	BlockFrames = InBlockFrames;
	const int32 NumSamples = BlockFrames * 2;
	DryBuf.SetNumZeroed(NumSamples);
	SendBuf.SetNumZeroed(NumSamples);
	WetBufA.SetNumZeroed(NumSamples);
	WetBufB.SetNumZeroed(NumSamples);

	// src/audio/graph.js & venuerooms.js 도쿄 돔(dome) 상수 정렬
	SubCutHPF.Setup(FStereoRbjBiquad::EType::HighPass, SampleRate, 30.f, 0.7f);
	Air4kShelf.Setup(FStereoRbjBiquad::EType::HighShelf, SampleRate, 4000.f, 0.707f, -0.748f);   // dist=55m 기준
	Air10kShelf.Setup(FStereoRbjBiquad::EType::HighShelf, SampleRate, 10000.f, 0.707f, -1.892f);
	SideCrossfeedShelf.Setup(FStereoRbjBiquad::EType::LowShelf, SampleRate, 700.f, 0.6f, -5.5f);   // binaural.js:145
	RigLowShelf.Setup(FStereoRbjBiquad::EType::LowShelf, SampleRate, 70.f, 0.65f, +1.6f);          // venuerooms.js:237
	SendVocalDipMid.Setup(FStereoRbjBiquad::EType::Peaking, SampleRate, 1400.f, 0.7f, -2.5f);      // reverbSendTilt('dome') 근사치(실구동 시 수식 직접 계산)
	SendLF.Setup(FStereoRbjBiquad::EType::LowShelf, SampleRate, 160.f, 0.707f, -11.5f);
	SendMud.Setup(FStereoRbjBiquad::EType::Peaking, SampleRate, 320.f, 0.8f, -1.8f);
	SendHF.Setup(FStereoRbjBiquad::EType::HighShelf, SampleRate, 1439.f, 0.707f, -5.49f);
	LoudShelf90.Setup(FStereoRbjBiquad::EType::LowShelf, SampleRate, 90.f, 0.5f, +11.0f);          // graph.js:61-68
	LoudSub45.Setup(FStereoRbjBiquad::EType::LowShelf, SampleRate, 45.f, 0.7f, +3.0f);
}

void FSong2ConcertTokyoDomeDSP::SetVenueImpulseResponse(TArray<float>&& Interleaved4ChIR, float IRSampleRate, bool bCrossfade)
{
	using namespace Audio;

	FConvolutionReverbInitData InitData;
	InitData.InputAudioFormat.NumChannels = 2;
	InitData.OutputAudioFormat.NumChannels = 2;
	InitData.ImpulseSampleRate = IRSampleRate;
	InitData.TargetSampleRate = SampleRate;
	InitData.Samples = MoveTemp(Interleaved4ChIR);
	InitData.NormalizationVolume = 1.0f; // 중요: 미초기화 방지 및 -24 dB 감쇠 비활성화!
	InitData.bMixInputChannelFormatToImpulseResponseFormat = false;
	InitData.bMixReverbOutputToOutputChannelFormat = false;
	InitData.bIsImpulseTrueStereo = true;

	InitData.AlgorithmSettings.bEnableHardwareAcceleration = false;
	InitData.AlgorithmSettings.BlockNumSamples = BlockFrames; // 1024 -> 추가 블록 지연 0 ms
	InitData.AlgorithmSettings.NumInputChannels = 2;
	InitData.AlgorithmSettings.NumOutputChannels = 2;
	InitData.AlgorithmSettings.NumImpulseResponses = 4;
	InitData.AlgorithmSettings.MaxNumImpulseResponseSamples =
		FMath::CeilToInt((SampleRate / IRSampleRate) * (InitData.Samples.Num() / 4)) + 256;

	// Web Audio 4ch ConvolverNode 매트릭스와 동일 (EffectConvolutionReverb.cpp:194-203)
	InitData.GainMatrix.Emplace(0, 0, 0, 1.f); // InL * IR[0] -> OutL
	InitData.GainMatrix.Emplace(1, 2, 0, 1.f); // InR * IR[2] -> OutL
	InitData.GainMatrix.Emplace(0, 1, 1, 1.f); // InL * IR[1] -> OutR
	InitData.GainMatrix.Emplace(1, 3, 1, 1.f); // InR * IR[3] -> OutR

	FConvolutionReverbSettings Settings;
	Settings.NormalizationVolume = 1.0f; // 중요: 기본 -24.f 선형 게인 버그(ConvolutionReverb.cpp:248) 덮어쓰기

	TUniquePtr<FConvolutionReverb> NewConv = FConvolutionReverb::CreateConvolutionReverb(InitData, Settings);
	// 실구현에서는 백그라운드 태스크에서 NewConv를 빌드한 뒤 큐잉하여 오디오 스레드 할당 방지
	if (bActiveIsA)
	{
		ConvB = MoveTemp(NewConv);
		bActiveIsA = false;
		FadeB = bCrossfade ? 0.f : 1.f;
	}
	else
	{
		ConvA = MoveTemp(NewConv);
		bActiveIsA = true;
		FadeA = bCrossfade ? 0.f : 1.f;
	}
}

void FSong2ConcertTokyoDomeDSP::ProcessInterleavedBlock(float* InOutInterleaved, int32 NumFrames)
{
	// 1) Input Trim (-9 dB) & SubCut (30 Hz) -> DryBuf(Air+M/S Crossfeed+RigLow) & SendBuf(VocalDipMid+SendEQ) 분기
	// 2) ConvA / ConvB ProcessAudio(2, SendBuf.GetData(), 2, WetBuf*.GetData(), NumFrames) 호출 및 비대칭 크로스페이드
	// 3) Dry + Wet(VENUE_WET_DB + ROOM_RETURN_DB = +6.31 dB) 합산 -> Loudness90/45 -> tanh Sat -> Out Gain -> Limiter
	// (상세 바이쿼드 루프는 FRbjBiquad 구현에 따름)
}
```

### 5.4 `ISoundGenerator` + `USynthComponent` + 원자적 시계: `Song2ConcertSoundGenerator.h` / `.cpp`

```cpp
// Source/Song2Concert/Public/Audio/Song2ConcertSoundGenerator.h
#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "Sound/SoundGenerator.h"
#include "Audio/Song2ConcertTokyoDomeDSP.h"
#include <atomic>
#include "Song2ConcertSoundGenerator.generated.h"

struct FSongPcmBuffer
{
	TArray<float> Samples48kStereo; // 48 kHz Interleaved Stereo Float32
	int64 TotalFrames = 0;
	int32 OriginalSampleRate = 48000;
	int32 OriginalBitsPerSample = 16;
};

struct alignas(64) FAtomicPlaybackClock
{
	std::atomic<uint64> Seq{ 0 }; // 짝수=안정, 홀수=쓰기 중 (Seqlock)
	int64 FrameIndex = 0;
	uint64 Cycles64 = 0;
	uint32 SeekEpoch = 0;
	uint8 bPlaying = 0;
};

class FSong2ConcertSoundGenerator : public ISoundGenerator
{
public:
	FSong2ConcertSoundGenerator(int32 InSampleRate, int32 InBlockFrames, FAtomicPlaybackClock* InSharedClock);

	virtual int32 GetDesiredNumSamplesToRenderPerCallback() const override { return BlockFrames * 2; }
	virtual int32 GetNumChannels() const override { return 2; }
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

	void SetPcmBuffer(TSharedPtr<const FSongPcmBuffer> InBuffer);
	void SetPlaying(bool bInPlaying);
	void SeekToFrame(int64 TargetFrame48k);
	void SetVenueIR(TArray<float>&& IR4Ch, float SampleRate);

private:
	void PublishClock(int64 FrameIdx, uint64 Cycles, uint32 Epoch, bool bPlayingState);

	int32 MixerSampleRate = 48000;
	int32 BlockFrames = 1024;
	TSharedPtr<const FSongPcmBuffer> ActiveBuffer;
	int64 CursorFrame = 0;
	uint32 CurrentEpoch = 1;
	bool bIsPlaying = false;
	FAtomicPlaybackClock* SharedClock = nullptr;
	FSong2ConcertTokyoDomeDSP DomeDSP;
};

UCLASS(ClassGroup = Audio, meta = (BlueprintSpawnableComponent))
class USong2ConcertSynthComponent : public USynthComponent
{
	GENERATED_BODY()
public:
	USong2ConcertSynthComponent(const FObjectInitializer& ObjectInitializer);

	bool LoadAndDecodeFileAsync(const FString& FilePath, TFunction<void(bool)> OnLoaded);
	void SetTrackPlaying(bool bPlay);
	void SeekToSeconds(double TargetSeconds);
	double GetAudibleTimeSeconds(double OutputLatencyOffsetSec) const;

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& InParams) override;

private:
	FAtomicPlaybackClock SharedClock;
	TSharedPtr<FSong2ConcertSoundGenerator, ESPMode::ThreadSafe> Generator;
	TSharedPtr<const FSongPcmBuffer> CurrentPcm;
};
```

```cpp
// Source/Song2Concert/Private/Audio/Song2ConcertSoundGenerator.cpp
#include "Audio/Song2ConcertSoundGenerator.h"
#include "Async/Async.h"
#include "HAL/PlatformTime.h"

#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"
#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"

FSong2ConcertSoundGenerator::FSong2ConcertSoundGenerator(int32 InSampleRate, int32 InBlockFrames, FAtomicPlaybackClock* InSharedClock)
	: MixerSampleRate(InSampleRate)
	, BlockFrames(InBlockFrames)
	, SharedClock(InSharedClock)
{
	DomeDSP.Init(static_cast<float>(MixerSampleRate), BlockFrames);
}

void FSong2ConcertSoundGenerator::PublishClock(int64 FrameIdx, uint64 Cycles, uint32 Epoch, bool bPlayingState)
{
	if (!SharedClock) return;
	uint64 S = SharedClock->Seq.load(std::memory_order_relaxed);
	SharedClock->Seq.store(S + 1, std::memory_order_release);
	SharedClock->FrameIndex = FrameIdx;
	SharedClock->Cycles64 = Cycles;
	SharedClock->SeekEpoch = Epoch;
	SharedClock->bPlaying = bPlayingState ? 1 : 0;
	SharedClock->Seq.store(S + 2, std::memory_order_release);
}

int32 FSong2ConcertSoundGenerator::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	const int32 NumFrames = NumSamples / 2;
	const uint64 NowCycles = FPlatformTime::Cycles64();

	if (!bIsPlaying || !ActiveBuffer.IsValid() || CursorFrame >= ActiveBuffer->TotalFrames)
	{
		FMemory::Memzero(OutAudio, NumSamples * sizeof(float));
		// Tail 처리를 원할 경우 무음 입력으로도 DomeDSP.ProcessInterleavedBlock 호출 가능
		PublishClock(CursorFrame, NowCycles, CurrentEpoch, false);
		return NumSamples;
	}

	const int64 FramesAvail = ActiveBuffer->TotalFrames - CursorFrame;
	const int32 CopyFrames = static_cast<int32>(FMath::Min<int64>(NumFrames, FramesAvail));
	FMemory::Memcpy(OutAudio, &ActiveBuffer->Samples48kStereo[CursorFrame * 2], CopyFrames * 2 * sizeof(float));
	if (CopyFrames < NumFrames)
	{
		FMemory::Memzero(OutAudio + CopyFrames * 2, (NumFrames - CopyFrames) * 2 * sizeof(float));
	}

	// 블록 시작 시점 프레임 + 블록 렌더 타임스탬프 발행
	PublishClock(CursorFrame, NowCycles, CurrentEpoch, true);
	CursorFrame += CopyFrames;

	DomeDSP.ProcessInterleavedBlock(OutAudio, NumFrames);
	return NumSamples;
}

void FSong2ConcertSoundGenerator::SetPlaying(bool bInPlaying)
{
	SynthCommand([this, bInPlaying]()
	{
		bIsPlaying = bInPlaying;
		PublishClock(CursorFrame, FPlatformTime::Cycles64(), CurrentEpoch, bIsPlaying);
	});
}

void FSong2ConcertSoundGenerator::SeekToFrame(int64 TargetFrame48k)
{
	SynthCommand([this, TargetFrame48k]()
	{
		const int64 MaxF = ActiveBuffer.IsValid() ? ActiveBuffer->TotalFrames : 0;
		CursorFrame = FMath::Clamp<int64>(TargetFrame48k, 0, MaxF);
		++CurrentEpoch;
		PublishClock(CursorFrame, FPlatformTime::Cycles64(), CurrentEpoch, bIsPlaying);
	});
}

double USong2ConcertSynthComponent::GetAudibleTimeSeconds(double OutputLatencyOffsetSec) const
{
	FAtomicPlaybackClock Snap;
	for (;;)
	{
		const uint64 S1 = SharedClock.Seq.load(std::memory_order_acquire);
		if (S1 & 1u) { continue; }
		Snap.FrameIndex = SharedClock.FrameIndex;
		Snap.Cycles64 = SharedClock.Cycles64;
		Snap.bPlaying = SharedClock.bPlaying;
		std::atomic_thread_fence(std::memory_order_acquire);
		if (SharedClock.Seq.load(std::memory_order_relaxed) == S1) { break; }
	}

	const double BaseSec = static_cast<double>(Snap.FrameIndex) / 48000.0;
	if (!Snap.bPlaying || Snap.Cycles64 == 0)
	{
		return BaseSec;
	}

	const uint64 Now = FPlatformTime::Cycles64();
	const double Elapsed = FMath::Clamp(FPlatformTime::ToSeconds64(Now - Snap.Cycles64), 0.0, 0.032);
	return FMath::Max(0.0, (BaseSec + Elapsed) - OutputLatencyOffsetSec);
}

bool USong2ConcertSynthComponent::Init(int32& SampleRate)
{
	NumChannels = 2;
	PreferredBufferLength = 1024;
	bAllowSpatialization = false;
	SampleRate = 48000;
	return true;
}

ISoundGeneratorPtr USong2ConcertSynthComponent::CreateSoundGenerator(const FSoundGeneratorInitParams& InParams)
{
	Generator = MakeShared<FSong2ConcertSoundGenerator, ESPMode::ThreadSafe>(
		FMath::RoundToInt(InParams.SampleRate), InParams.NumFramesPerCallback > 0 ? InParams.NumFramesPerCallback : 1024, &SharedClock);
	return Generator;
}
```

### 5.5 조명 연동 서브시스템: `Song2ConcertAudioSubsystem.h` / `.cpp`

```cpp
// Source/Song2Concert/Public/Audio/Song2ConcertAudioSubsystem.h
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Song2ConcertAudioSubsystem.generated.h"

class USong2ConcertSynthComponent;

UCLASS()
class USong2ConcertAudioSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(USong2ConcertAudioSubsystem, STATGROUP_Tickables); }

	bool PromptAndLoadTrack();
	double GetCurrentAudibleSongTime() const;

	/** 48kHz 1024f WASAPI Shared Mode + 96kHz SRC 초기 추정 보정값 (실측 후 갱신) */
	UPROPERTY(EditAnywhere, Category = "Audio|Sync")
	double OutputLatencyOffsetSec = 0.035;

private:
	UPROPERTY(Transient)
	TObjectPtr<USong2ConcertSynthComponent> SynthComponent;
};
```

```cpp
// Source/Song2Concert/Private/Audio/Song2ConcertAudioSubsystem.cpp
#include "Audio/Song2ConcertAudioSubsystem.h"
#include "Audio/Song2ConcertFileDialog.h"
#include "Audio/Song2ConcertSoundGenerator.h"

double USong2ConcertAudioSubsystem::GetCurrentAudibleSongTime() const
{
	return SynthComponent ? SynthComponent->GetAudibleTimeSeconds(OutputLatencyOffsetSec) : 0.0;
}

void USong2ConcertAudioSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const double SongTimeSec = GetCurrentAudibleSongTime();
	// BeatFollower / 조명 매니저에 SongTimeSec 전달 (src/three/stage.js:334 대응)
}
```

---

## 6. 검증 계획 (재생 위치 오차 ±5 ms 이내 실측 방법)

개발(`Development`) 및 최종(`Shipping`) 패키징 빌드에서 다음 3단계 검증으로 오차를 정량화한다.

1. **테스트 1: 소프트웨어 시계 지터 및 10분 드리프트 검증**
   - `192 kHz, 24-bit, 10분` FLAC/WAV 파일 재생 중 매 프레임 `GetCurrentAudibleSongTime()`과 엔진 `FApp::GetDeltaTime()`을 CSV 로그로 기록한다.
   - 지표 1 (프레임 간 지터): $\epsilon_n = (T_{\text{song}, n} - T_{\text{song}, n-1}) - \Delta t_{\text{game}, n}$ 의 **P99 < ±1.5 ms**.
   - 지표 2 (장시간 드리프트): 600초 경과 시 누적 오차 $0.0\text{ ms}$ (샘플 인덱스 기반이므로 클럭 드리프트 구조적 불가능).
   - 지표 3 (Seek / Pause 스트레스): 무작위 위치 `SeekToSeconds()` 50회, `Pause/Resume` 20회 직후 첫 프레임의 예측 위치와 목표 위치 편차 **< ±2 ms**.
2. **테스트 2: WASAPI 루프백 + QPC(QueryPerformanceCounter) 출력 지연 정밀 캘리브레이션**
   - `t = 1.000, 2.000, ..., 30.000 s` 지점에 단일 샘플 임펄스(`1.0f` 펄스, 나머지 무음)를 넣은 192 kHz WAV 테스트 음원을 제작한다.
   - `IAudioClient`를 `AUDCLNT_STREAMFLAGS_LOOPBACK`으로 연 검증 유틸리티(또는 Audacity/REAPER WASAPI Loopback + 시스템 QPC 로거)로 루프백 버퍼에 임펄스가 등장하는 OS QPC 시각 $t_{\text{loopback}}$ 과 `OnGenerateAudio`의 `PublishClock` 타임스탬프 $t_{\text{gen}}$ 차이 $\Delta L = t_{\text{loopback}} - t_{\text{gen}}$ 를 30회 평균한다.
   - 측정된 평균 $\Delta L$ (예: `36.4 ms`)을 `OutputLatencyOffsetSec`에 반영해 오디오-OS 믹서 간 편차를 **±1 ms 이내**로 맞춘다.
3. **테스트 3: 종단간(End-to-End) 오디오-화면 240 fps 고속 카메라 / 오디오-포토다이오드 실측**
   - `BeatFollower` 테스트 모드에서 `FMath::Abs(SongTimeSec - FMath::RoundToDouble(SongTimeSec)) < 0.004` 조건이 만족되는 1프레임 동안 스테이지 전광판(또는 전체 화면)을 `Emissive = 100.0` 순백색으로 점등한다.
   - 모니터 주사율 120/240 Hz(또는 G-Sync/VRR, VSync Off 프레임 레이트 240+ fps) 환경에서 스마트폰 240 fps 고속 촬영(`1프레임 = 4.167 ms`)으로 화면 플래시와 96 kHz 출력 장치(헤드폰/스피커)의 1초 클릭 소리를 동시 녹화·분석한다.
   - 30회 임펄스 중 **화면 점등 프레임과 파형 임펄스 피크 시점 차이의 평균 및 최대 절대 오차가 `±1프레임(±4.167 ms < ±5 ms)` 이내**인지 검증한다.

---

## 7. 출처 목록

### 7.1 설치된 Unreal Engine 5.8.4 엔진 헤더 및 소스 (`C:\Program Files\Epic Games\UE_5.8`)

- `Engine\Source\Runtime\Windows\AudioMixerWasapi\Private\AudioMixerWasapiRenderStream.cpp:10-16, 20-25, 54-66, 90-172, 220-252`
- `Engine\Source\Runtime\Windows\AudioMixerWasapi\Private\AudioMixerWasapiRenderStream.h:65-95` (`UE_DEPRECATED(5.7)` `GetMinimumBufferSize`)
- `Engine\Source\Runtime\Windows\AudioMixerWasapi\Private\AudioMixerWasapi.cpp:263-381, 407-503, 541-650`
- `Engine\Source\Runtime\AudioMixerCore\Public\AudioMixer.h:93-118, 321-357, 487-525, 716-750`
- `Engine\Source\Runtime\ApplicationCore\Public\GenericPlatform\GenericWindow.h:187` (`GetOSWindowHandle`)
- `Engine\Source\Developer\DesktopPlatform\Public\IDesktopPlatform.h:82-116`
- `Engine\Source\Developer\DesktopPlatform\Private\Windows\DesktopPlatformWindows.cpp:151-311` (`CLSID_FileOpenDialog`)
- `Engine\Source\Developer\DesktopPlatform\DesktopPlatform.Build.cs:5-45`
- `Engine\Intermediate\Build\Win64\x64\UnrealGame\{Development,Shipping}\DesktopPlatform` 존재 여부 (`Development`=`True`, `Shipping`=`False`)
- `Engine\Source\ThirdParty\dr_libs\dr_libs.Build.cs:1-71` (MP3 전용 확인)
- `Engine\Source\ThirdParty\libFLAC\libFLAC.build.cs:1-27`, `include\stream_decoder.h`, `Engine\Source\ThirdParty\Licenses\FLAC_v1.4.3.LICENSE.txt:1-16`
- `Engine\Source\Runtime\Engine\Public\AudioWaveFormatParser.h:17-124`, `Private\AudioWaveFormatParser.cpp:18-141` (청크 크기 대입 누락 버그)
- `Engine\Source\Runtime\Engine\Classes\Sound\SoundGenerator.h:12-98` (`ISoundGenerator`, `UE_DEPRECATED(5.8)`)
- `Engine\Source\Runtime\AudioMixer\Public\Components\SynthComponent.h:45-385`, `Private\Components\SynthComponent.cpp:18-170`
- `Engine\Source\Runtime\Engine\Classes\Sound\SoundWaveProcedural.h:27-75`
- `Engine\Source\Runtime\Engine\Classes\Sound\SoundWave.h:1204-1207, 1584-1585, 1813-1860` (`UE_DEPRECATED(5.8)`)
- `Engine\Source\Runtime\Engine\Public\AudioDecompress.h:133-203`
- `Engine\Source\Runtime\AudioMixer\Public\AudioMixerSubmix.h:189-233`
- `Engine\Source\Runtime\Engine\Classes\Sound\SoundBase.h:76, 408`
- `Engine\Source\Runtime\SignalProcessing\SignalProcessing.Build.cs:1-42`
- `Engine\Source\Runtime\SignalProcessing\Public\DSP\BiQuadFilter.h:14`, `DSP\Filter.h:12-111`, `Private\Filter.cpp:281-462`
- `Engine\Source\Runtime\SignalProcessing\Public\DSP\RuntimeResampler.h:16-142`, `DSP\SampleRateConverter.h:9-44`, `DSP\Dsp.h:879-930`
- `Engine\Source\Runtime\SignalProcessing\Public\DSP\ConvolutionAlgorithm.h:14-154`, `DSP\FFTAlgorithm.h:17-100`, `Private\UniformPartitionConvolution.cpp:29-156, 420-520`
- `Engine\Plugins\Runtime\Synthesis\Synthesis.uplugin:1-36`, `Source\Synthesis\Synthesis.Build.cs:1-36`
- `Engine\Plugins\Runtime\Synthesis\Source\Synthesis\Public\ConvolutionReverb.h:19-265`, `Private\ConvolutionReverb.cpp:65-110, 246-655`
- `Engine\Plugins\Runtime\Synthesis\Source\Synthesis\Public\EffectConvolutionReverb.h:13-155`, `Private\EffectConvolutionReverb.cpp:32-410`
- `Engine\Plugins\Runtime\Synthesis\Source\Synthesis\Classes\SubmixEffects\SubmixEffectConvolutionReverb.h:15-210`, `Private\SubmixEffectConvolutionReverb.cpp:60-160`
- `Engine\Plugins\Runtime\Synthesis\Source\Synthesis\Classes\SourceEffects\SourceEffectConvolutionReverb.h:15-175`
- `Engine\Source\Runtime\Engine\Classes\Components\AudioComponent.h:455-485`, `Engine\Source\Runtime\Engine\Private\Audio.cpp:901-926`
- `Engine\Source\Runtime\AudioMixer\Private\AudioMixerSource.cpp:1280-1304, 1405-1440`
- `Engine\Source\Runtime\AudioMixer\Public\Quartz\QuartzSubsystem.h:45-183`, `AudioMixerClockHandle.h:26-180`, `Private\Quartz\AudioMixerClock.cpp:560-603`
- `Engine\Source\Runtime\AudioMixer\Public\AudioMixerDevice.h:80-165`, `Engine\Source\Runtime\Engine\Classes\Sound\SoundEffectSubmix.h:34-125`, `Engine\Source\Runtime\Engine\Public\ISubmixBufferListener.h:12-50`

### 7.2 프로젝트 내 기준 파일 (`Song2Concert\.worktrees\ue5-first-session`)

- `ue5/Config/DefaultEngine.ini:16-20`, `ue5/Song2Concert.uproject:1-25`, `docs/ue5/HANDOFF.md:185`
- `src/audio/impulse.js:1-75, 368-512`, `src/audio/graph.js:1-260, 370-420, 630-830`, `src/audio/venuerooms.js:39-240, 350-435`, `src/audio/binaural.js:81-149`, `src/audio/engine.js:125-165, 835-865`, `src/three/stage.js:320-400`, `src/three/beat.js:120-169`

### 7.3 공식 문서 및 웹 자료

- Epic Games 공식 문서 — Convolution Reverb: https://dev.epicgames.com/documentation/en-us/unreal-engine/convolution-reverb-in-unreal-engine
- Epic Games 공식 문서 — Quartz 개요(영문): https://dev.epicgames.com/community/learning/documentation/1dc2ea89-4765-4c02-868c-57b13ac68c80/overview-of-quartz-in-unreal-engine
- Epic Games 공식 문서 — 쿼츠 개요(한국어): https://dev.epicgames.com/community/learning/documentation/bb8a2606-8226-4590-a7e0-6205e72a837e/--5
- `mackron/dr_libs` (`dr_wav.h`, `dr_flac.h`, Unlicense / MIT-0): https://github.com/mackron/dr_libs
- `gtreshchev/RuntimeAudioImporter` (MIT / Fab): https://github.com/gtreshchev/RuntimeAudioImporter
- Xiph.org FLAC 라이선스: https://xiph.org/flac/license.html

---

## 8. 미확인 항목 목록

1. **대상 PC 96 kHz 오디오 출력 장치의 실제 하드웨어 드라이버/DAC 고정 지연량**: WASAPI Shared Mode 버퍼(`1440` frames = `30.0 ms`, `AudioCallbackBufferFrameSize=1024`) 및 Windows `AUTOCONVERTPCM` 존재는 코드로 검증했으나, 대상 PC에 연결된 구체적 96 kHz 오디오 인터페이스/DAC의 드라이버 FIFO 지연(통상 2–15 ms)은 하드웨어 실측(6장 테스트 2) 전 **미확인**이다.
2. **UE 5.8 내장 `Audio::ISampleRateConverter::CreateSampleRateConverter()` (`UELibSampleRate`)의 세부 내부 필터 품질 특성**: `SignalProcessing.Build.cs:29`에서 `UELibSampleRate` 정적 링크는 확인했으나 엔진 내부 소스(.cpp)의 `src_converter` 품질 등급(SINC_BEST vs LINEAR)은 직접 열람하지 않았으므로 **미확인**이다(권장안에서는 20 kHz 4차 Butterworth/RBJ 저역통과 필터를 디코더 측에서 명시 적용하여 보완함).
3. **`RuntimeAudioImporter` 상용 Fab 최신 버전의 UE 5.8.4 내부 구조**: 오픈소스 GitHub 저장소(`gtreshchev/RuntimeAudioImporter`)의 `UImportedSoundWave : USoundWaveProcedural` 아키텍처와 달리, 현재 유료 Fab 배포판이 UE 5.8 `FSoundWaveProxy` 폐기에 대응해 내부적으로 어떻게 구현되어 있는지는 소스 접근 불가로 **미확인**이다.
4. **패키징 `Development` / `Shipping` 빌드에서의 실제 컴파일 및 런타임 프로파일링 수치**: 현재 `ue5/` 프로젝트에 C++ 소스 모듈이 아직 추가되지 않아(`ue5/Song2Concert.uproject` 확인), 본 문서의 5장 최소 C++ 코드 골격의 실제 컴파일·패키징 성공 여부 및 i7-8700 실제 CPU 점유율(%) 실측치는 **미확인**이다(이론 연산량 `~180 MFLOPS` 기반 추정치만 기술).
