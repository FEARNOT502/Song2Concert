# UE 5.8.4 도쿄 돔 런타임 오디오

## 통합 계약

- 게임 인스턴스에서 `US2CAudioSubsystem`을 얻는다. `OpenAudioFileDialog(OutPath)`가 성공하면 `LoadAndPlay(OutPath)`를 호출한다. 첫 함수는 게임 창 HWND를 소유자로 사용하는 Win32 `IFileOpenDialog`로 FLAC과 WAV를 선택한다. 취소는 false를 반환한다. 두 번째 함수의 true는 작업 큐 등록을 뜻한다. 완료 및 실패는 게임 스레드의 `OnSongLoaded(Path, DurationSeconds)`와 `OnPlaybackError(Message)`로 전달한다. `Public/Audio/S2CAudioSubsystem.h:12-42`, `Private/Audio/S2CAudioSubsystem.cpp:42-127`.
- 디코딩, 리샘플링, IR 읽기 및 컨볼루션 FFT 초기화는 워커에서 수행한다. UE 소스 이펙트의 임시 프리셋과 IR UObject만 게임 스레드에서 준비한다. 파일 교체 요청 번호로 늦게 끝난 이전 작업과 종료 중인 서브시스템의 결과를 버린다. 기존 곡은 새 곡 준비가 끝날 때까지 재생된다. `OnSongLoaded`에서 `GetAnalysisPcm`을 한 번 읽어 분석 쪽에 넘기고, 조명은 게임 프레임마다 `GetPlaybackState`의 초와 `SeekEpoch`를 읽는다. 분석 복사는 곡 로드 시에 사용한다. `Private/Audio/S2CAudioSubsystem.cpp:87-176,202-216,275-314`, `Public/S2CPlaybackTypes.h:12-22`.
- `USynthComponent`가 48 kHz 스테레오 `ISoundGenerator`를 사용한다. 오디오 요청은 1,024프레임, 내부 DSP는 256프레임 블록이다. 요청 크기가 바뀌어도 내부 잔향 블록의 남은 출력을 이어서 넘긴다. 시계의 프레임은 내부에서 미리 계산한 수량 대신 요청에 커밋한 곡 프레임을 센다. `Private/Audio/S2CAudioSynthComponent.cpp:5-33`, `Private/Audio/S2CAudioRender.h:28-56`, `Private/Audio/S2CAudioRender.cpp:50-114`.
- 게임→렌더 전송은 재생 여부, 시작 프레임, 제어 번호를 묶는다. 렌더→게임 스냅샷은 제어 번호, `Cycles64`, 블록 안의 곡 시작/끝 프레임을 묶는다. 값은 모두 원자적 필드이며 시퀀스가 해당 스냅샷의 일관성을 확인한다. Seek는 목표 위치와 epoch를 즉시 반환하고, Pause는 청취 위치를 저장해 고정한다. 렌더는 다음 요청에서 제어를 받으며 DSP는 잔향 꼬리를 최대 6초 처리한다. 곡 마지막 청취 위치에서 재생 상태가 false가 되며 다음 Play는 처음부터 시작한다. 이미 믹서나 장치로 보낸 샘플은 버퍼를 따라 출력된다. `Private/Audio/S2CAudioRender.cpp:7-34,62-114`, `Private/Audio/S2CAudioSubsystem.cpp:212-301`, 웹 `src/audio/engine.js:761-793,808-858`.
- `OutputLatencyOffsetSec` 초기값은 35 ms로 Blueprint에서 조정할 수 있다. 설계의 48 kHz/1,024프레임 조건은 한 요청당 21.333 ms이며, WASAPI 공유 모드 큐와 DSP 처리 여유를 포함한 초기 보정값이다. 구현의 4× FIR과 리미터 고정 지연은 합계 117.5 샘플, 약 2.448 ms다. LR4 등의 주파수별 위상은 별도다. 스냅샷 이후 경과 시간에서 35 ms를 빼고, 같은 재생 구간에서는 마지막 보고 시각과 현재 렌더 종료 프레임 사이로 제한한다. 35 ms는 장치에서 측정한 값이 아니다. `ue5/Config/DefaultEngine.ini:16-20`, `docs/ue5/audio-ue/UE58_RUNTIME_AUDIO_DESIGN.md:30-38,198-209`, `Public/Audio/S2CAudioSubsystem.h:39-42`, `Private/Audio/S2CAudioSubsystem.cpp:281-301`, `Private/Audio/S2CDomeDsp.cpp:370-373`.

UE 파일 경로의 `Public/`과 `Private/`는 `ue5/Source/Song2Concert/` 아래를 가리킨다.

## 디코딩과 리샘플링

- `dr_flac.h`와 `dr_wav.h`는 마크론 원본 커밋 `e381981afa52800b9a3864df548353ff67252fbc`의 사본이다. Win32 wide 파일 경로를 사용하며 16/24/32비트, 44.1–192 kHz, 모노/스테레오 FLAC 및 정수/float PCM WAV를 연다. 원본이 모노면 재생 좌우에 복제한다. 분석은 원본 채널 평균을 만든 뒤 독립적으로 22,050 Hz로 바꾼다. `Private/Audio/S2CAudioDecode.cpp:41-148,209-236`, 웹 `src/audio/engine.js:465-533`, `src/songMap.js:62-87`. [dr_libs 고정 커밋](https://github.com/mackron/dr_libs/commit/e381981afa52800b9a3864df548353ff67252fbc)
- 자체 리샘플러는 512개 위상의 대칭 Blackman-windowed sinc 필터를 사용한다. 차단 중심은 두 레이트 중 낮은 Nyquist의 90%이며, 커널 길이는 `2×ceil(24/min(1, 출력률/입력률))`이다. 위상별 DC 이득을 1로 보정하고 출력 시각을 원본 샘플 좌표에 직접 대응시킨다. 양 끝은 영점 패딩한다. 같은 샘플레이트면 그대로 전달한다. 설치된 엔진의 `ISampleRateConverter`는 선형 보간이므로 이 경로에서는 사용하지 않았다. `Private/Audio/S2CAudioDecode.cpp:152-207`, 설치 엔진 `Engine/Source/Runtime/SignalProcessing/Private/SampleRateConverter.cpp:70-124`.

## 웹 DSP 대응

| 단계 | UE 처리 | 근거 |
| --- | --- | --- |
| 입력·공기 | 트림 −9 dB, HP 30 Hz/Q .7, 4 kHz HS −.759942 dB, 10 kHz HS −1.922206 dB | UE `Private/Audio/S2CDomeDsp.cpp:13-16,46-48,253-264`, 웹 `src/audio/graph.js:392-422`, `src/audio/venuerooms.js:89-96` |
| 트랜지언트 | 70/220/4200 Hz 병렬 BP, Q 1.2/1.2/.9, amount 1.5/1.3/1.35, 반환 1/.9/.8. 빠른 포락선 .8/30 ms와 느린 포락선 40/250 ms, 증가분 상한 2 및 2 ms 평활 | UE `Private/Audio/S2CDomeDsp.cpp:17-20,52-55,223-232,265-271`, 웹 `src/audio/graph.js:420-441`, `public/transient-processor.js:32-46,73-105` |
| 센터 보컬 | 2600 Hz BP와 300 Hz +7 dB/5 kHz −6 dB의 스테레오 비교 경로, 게이트 .12, 보정 상한 .63. 4 kHz 밝기 보정은 +2.5 dB의 증가분, Live의 1 kHz는 +1.5 dB의 증가분 | UE `Private/Audio/S2CDomeDsp.cpp:21-26,56-60,234-281`, 웹 `src/audio/graph.js:451-484,584-635`, `public/vocal-anchor-processor.js:52-79,105-145` |
| Dry M/S | S에만 700 Hz LS −5.5 dB, 스테레오 복원 후 70 Hz LS +1.6 dB 및 Dry unity | UE `Private/Audio/S2CDomeDsp.cpp:27-30,375-389`, 웹 `src/audio/graph.js:536-582,724-730`, `src/audio/venuerooms.js:230-237` |
| Wet EQ | M에만 1400 Hz/Q .7 peak −1.712293 dB. 복원 후 160 Hz LS −15.456171 dB, 320 Hz/Q .8 peak −1.593142 dB, 1439 Hz HS −7.14 dB | UE `Private/Audio/S2CDomeDsp.cpp:31-33,375-389`, 웹 `src/audio/graph.js:647-722,877-889` |
| True-stereo IR | 48 kHz/240,000프레임. `Audio::FConvolutionReverb` 입력 둘, 출력 둘, 경로 L→L, L→R, R→L, R→R. 소스 이펙트 프리셋의 IR과 설정에 `NormalizationVolumeDb=0`을 각각 명시해 엔진의 초기화와 실시간 처리에 선형 `NormalizationVolume=1`을 전달. `ProjectContentDir()/NonAssets/IR/tokyo-dome-general.wav`에서 읽음 | UE `Private/Audio/S2CDomeDsp.cpp:161-203`, `Private/Audio/S2CAudioDecode.cpp:59-67,238-245`, `Private/Audio/S2CAudioSubsystem.cpp:26,104-143`, 웹 `src/audio/graph.js:698-722`, `src/audio/impulse.js:480-512` |
| Wet/볼륨 | 기본 62%, Wet `max(−40,6.313061+.24×(p−62)−(Live?1.4:0))` dB. 볼륨 .85. 현재 트랙 제어 변경은 20 ms 지수 평활 | UE `Private/Audio/S2CDomeDsp.cpp:205-209,391-409`, `Public/Audio/S2CAudioSubsystem.h:62-65`, 웹 `src/audio/graph.js:994-998`, `src/audio/engine.js:718-738`, `src/audio/venuerooms.js:126-138,174-181` |
| Live와 Crowd | 파일명 및 FLAC Vorbis/WAV INFO의 제목·앨범으로 Live 판단. Wet −1.4 dB, 믹스 −1.5 dB, 보컬 증가분 추가. Crowd S HP/LP 250/8000 Hz, S/M의 1500 Hz 검출, amount 4.5, FFT 1024/hop 256, 톤 분리와 좌우 all-pass | UE `Private/Audio/S2CAudioDecode.cpp:27-56,115-127,209-215`, `Private/Audio/S2CDomeDsp.cpp:37-40,46-51,255-261,391-409`, `Private/Audio/S2CCrowdLift.cpp:19-154`, 웹 `src/audio/live.js:25-46`, `src/audio/graph.js:371-377,486-534,813-836`, `public/crowd-lift-processor.js:65-355` |
| 버스 EQ와 Glue | LS 90 Hz +11 dB, LS 45 Hz +3 dB, Glue threshold −13.8 dBFS, ratio 1.44:1, knee 12 dB, HP 120 Hz 검출 및 30/250 ms 포락선 | UE `Private/Audio/S2CDomeDsp.cpp:34-44,283-294,402-409`, 웹 `src/audio/graph.js:61-68,732-773`, `public/glue-processor.js:25-54,117-155` |
| 포화와 리미터 | 4× FIR 보간 → `tanh(.25×clamp(x,−6,6))/.25` → 복원, +1.08 dB 메이크업, 볼륨, 160 Hz LR4 분할, −1.5 dBFS 기준, 2 ms lookahead와 120 ms release. 웹과 같은 합산 소프트 니 | UE `Private/Audio/S2CDomeDsp.cpp:296-373,402-409`, 웹 `src/audio/graph.js:248-264,745-795`, `public/limiter-processor.js:29-30,79-116,133-146,208-246` |

Web Audio HP/LP의 Q는 dB로 변환해 계수를 맞춰야 한다. 셸프는 Q 값과 무관하게 S=1이며, worklet의 직접 구현 Butterworth HP/LP는 선형 Q를 받는다. `Private/Audio/S2CDomeDsp.cpp:104-151`. [W3C BiquadFilterNode](https://www.w3.org/TR/webaudio-1.0/#BiquadFilterNode)

IR 원본/복사본 SHA-256은 `2f8634e222099db2c71c936afbfa7b9cef3892f72c44037db9cb652db7390854`다.

UE 5.8.4 에디터 DLL에서는 `Audio::FConvolutionReverb`의 소멸자를 모듈 밖에 내보내지 않아 직접 소유 시 LNK2019가 발생했다. 공개된 `FSourceEffectConvolutionReverb`가 Synthesis 안에서 같은 엔진을 생성·해제하도록 연결했다. 이펙트 입출력은 스테레오로 고정하며 별도의 UE 서브믹스나 장치 채널 변환을 거치지 않는다. `Private/Audio/S2CDomeDsp.cpp:161-203`, 설치 엔진 `Synthesis/Public/ConvolutionReverb.h:145-171`, `Synthesis/Private/EffectConvolutionReverb.cpp:187-204,241-249`, `Synthesis/Private/SourceEffectConvolutionReverb.cpp:20-45,55-97`.

## 빌드와 테스트

설치 엔진 `5.8.4`(changelist 58902052), Win64 Development. `Build.bat`를 `-Project=.../ue5/Song2Concert.uproject -WaitMutex`로 실행했다. `UnrealEditor-Cmd.exe`는 `-ExecCmds="Automation RunTests Song2Concert.Audio; Quit" -unattended -nullrhi -nop4 -nosplash -log`에 stdout 및 별도 로그 출력을 더해 실행했고 종료 코드 0으로 완료했다. 소스는 `Private/Audio/Tests/S2CAudioTests.cpp:41-269`에 있다.

### 게임 빌드 마지막 10줄

```text
[9/10] Link [x64] Song2Concert.exe
   C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\ue5\Binaries\Win64\Song2Concert.lib 라이브러리 및 C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\ue5\Binaries\Win64\Song2Concert.exp 개체를 생성하고 있습니다.
[10/10] WriteMetadata Song2Concert.target [NoUba]

Total time in Unreal Build Accelerator local executor: 86.98 seconds
Output binary: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\ue5\Binaries\Win64\Song2Concert.exe

Result: Succeeded
Total execution time: 94.10 seconds
Trace written to file C:\Users\ljwoo\AppData\Local\UnrealBuildTool\Trace.uba with size 13.9kb
```

### 에디터 빌드 마지막 10줄

```text
   C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-first-session/ue5/Intermediate/Build/Win64/x64/UnrealEditor/Development/Song2Concert/UnrealEditor-Song2Concert.lib 라이브러리 및 C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-first-session/ue5/Intermediate/Build/Win64/x64/UnrealEditor/Development/Song2Concert/UnrealEditor-Song2Concert.exp 개체를 생성하고 있습니다.
[9/10] Link [x64] UnrealEditor-Song2Concert.dll
[10/10] WriteMetadata Song2ConcertEditor.target [NoUba]

Total time in Unreal Build Accelerator local executor: 28.40 seconds
Output binary: C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe

Result: Succeeded
Total execution time: 37.23 seconds
Trace written to file C:\Users\ljwoo\AppData\Local\UnrealBuildTool\Trace.uba with size 9.4kb
```

### 자동화 수치 전체

EQ 참조는 Chromium 157.0.8103.79의 48 kHz `OfflineAudioContext`에서 `BiquadFilterNode.getFrequencyResponse([1000])`로 얻었다. UE는 1 kHz 사인 입력과 출력의 정상 구간 RMS를 비교했다. EQ 허용치는 ±0.2 dB, 기기 없는 시계 테스트 허용치는 ±5 ms다. IR 비교는 오프셋 0 및 선형 이득 1 그대로 실행했다. `Private/Audio/Tests/S2CAudioTests.cpp:111-269`.

```text
Found 4 automation tests based on 'Song2Concert.Audio'
Test Completed. Result={Success} Name={Decode} Path={Song2Concert.Audio.Decode}
pcm16.wav: 384 playback frames, 176 mono frames, stereo max error 0 FS, mono max error 0 FS
pcm16.flac: 384 playback frames, 176 mono frames, stereo max error 0 FS, mono max error 0 FS
pcm24.wav: 256 playback frames, 118 mono frames, stereo max error 0 FS, mono max error 0 FS
pcm24.flac: 256 playback frames, 118 mono frames, stereo max error 0 FS, mono max error 0 FS
192000 -> 48000 Hz, 1000 Hz tone: -0.00668 dB
192000 -> 48000 Hz, 30000 Hz tone: -98.73069 dB
192000 -> 22050 Hz, 1000 Hz tone: 0.00859 dB
192000 -> 22050 Hz, 30000 Hz tone: -136.12504 dB
Test Completed. Result={Success} Name={Equalizer1kHz} Path={Song2Concert.Audio.Equalizer1kHz}
Input HP: UE 0.004477 dB, web 0.004476 dB, delta +0.000000 dB
Air 4 kHz: UE -0.002715 dB, web -0.002714 dB, delta -0.000000 dB
Air 10 kHz: UE -0.000103 dB, web -0.000103 dB, delta -0.000000 dB
Transient 70 Hz: UE -24.666330 dB, web -24.666331 dB, delta +0.000001 dB
Transient 220 Hz: UE -14.475088 dB, web -14.475088 dB, delta +0.000001 dB
Transient 4.2 kHz: UE -11.589981 dB, web -11.589980 dB, delta -0.000001 dB
Anchor BP: UE -6.244717 dB, web -6.244717 dB, delta -0.000000 dB
Anchor low shelf: UE 0.062043 dB, web 0.062043 dB, delta -0.000000 dB
Anchor high shelf: UE -0.009003 dB, web -0.009003 dB, delta -0.000000 dB
Vocal Bright BP: UE -8.005869 dB, web -8.005869 dB, delta -0.000000 dB
Live Voice BP: UE -0.000000 dB, web 0.000000 dB, delta -0.000000 dB
Dry side: UE -1.096913 dB, web -1.096913 dB, delta -0.000000 dB
Dry rig: UE 0.000038 dB, web 0.000038 dB, delta +0.000000 dB
Wet mid: UE -1.388389 dB, web -1.388389 dB, delta -0.000000 dB
Wet low: UE -0.016265 dB, web -0.016265 dB, delta +0.000000 dB
Wet mud: UE -0.264091 dB, web -0.264091 dB, delta -0.000000 dB
Wet high: UE -1.418018 dB, web -1.418018 dB, delta +0.000000 dB
Bus low: UE 0.000925 dB, web 0.000926 dB, delta -0.000000 dB
Bus sub: UE 0.000013 dB, web 0.000012 dB, delta +0.000000 dB
Crowd HP: UE 0.304964 dB, web 0.304964 dB, delta -0.000000 dB
Crowd LP: UE 0.064130 dB, web 0.064130 dB, delta -0.000000 dB
Crowd detectors: UE -0.265674 dB, web -0.265674 dB, delta -0.000000 dB
Glue detector HP: UE -0.000895 dB, web -0.000895 dB, delta -0.000000 dB
Limiter LP section: UE -31.862225 dB, web -31.862225 dB, delta +0.000000 dB
Limiter HP section: UE -0.002829 dB, web -0.002829 dB, delta -0.000000 dB
Test Completed. Result={Success} Name={PlaybackClock} Path={Song2Concert.Audio.PlaybackClock}
Seek first read 2.345687500 s, error 0.009500 ms; 10 s / 10001 reads, max frame-clock error 0.000067 ms, monotonic true, 480256 rendered frames
Pause froze at 12.310688 s; paused backward seek 1.000000 s, SeekEpoch 2
Test Completed. Result={Success} Name={TrueStereoImpulse} Path={Song2Concert.Audio.TrueStereoImpulse}
L->L IR ch0: offset 0 frames, gain delta -0.0000003 dB, max error 4.19095159e-09 FS, residual -133.96 dB
L->R IR ch1: offset 0 frames, gain delta 0.0000001 dB, max error 2.98023224e-08 FS, residual -134.95 dB
R->L IR ch2: offset 0 frames, gain delta -0.0000000 dB, max error 2.98023224e-08 FS, residual -135.35 dB
R->R IR ch3: offset 0 frames, gain delta -0.0000004 dB, max error 6.98491931e-09 FS, residual -133.70 dB
**** TEST COMPLETE. EXIT CODE: 0 ****
```

원본 로그는 `ue5/Saved/Logs/S2CAudioAutomation-Requested.log:1871-1949`에 있다.

## Claude Code 인계

- `NonAssets/IR` 디렉터리를 **Additional Non-Asset Directories To Copy**로 패키징 스테이징한다. 네이티브 파일 열기로 읽으므로 loose 파일이 필요하다. 현재 .gitignore의 *.wav와 *.flac 규칙에 걸리는 IR과 4개 합성 테스트 파일을 함께 추적한다. `Private/Audio/S2CAudioSubsystem.cpp:104-113`, `Private/Audio/S2CAudioDecode.cpp:98-139`.
- 조명 업데이트는 `GetPlaybackState().SongTimeSeconds`와 `SeekEpoch`를 사용한다. 분석은 `OnSongLoaded` 이후 `GetAnalysisPcm`의 22,050 Hz 입력에서 시작한다. 현재 `Song2Concert.Build.cs`의 모듈과 Windows 시스템 라이브러리로 구현했다. `Public/Audio/S2CAudioSubsystem.h:12-42`, `Public/S2CPlaybackTypes.h:12-22`.

## 남은 차이와 미확인

- 공연장이 고정된 도쿄 돔 전용 재생이다. 웹의 공연장 간 컨볼버 교차전환(0.25초 in/1.20초 out), 곡 교체 시 이전 곡 잔향 유지, Live 수동 오버라이드와 0.25초 상태 전환, WAV의 ID3 청크 메타데이터는 이 경로에 포함되지 않는다. FLAC Vorbis와 WAV INFO의 태그는 적용된다. `src/audio/graph.js:813-836,902-943`, `src/audio/engine.js:622-662`, `src/audio/metadata.js:234-253`, `Private/Audio/S2CAudioDecode.cpp:98-139`.
- 브라우저 WaveShaper의 필터와 UE의 4× FIR은 필터 계수가 다르다. 단별 EQ 및 IR은 수치 검증 범위이며, 전체 체인의 동일 PCM A/B 비교와 Live 크라우드 출력·CPU 프로파일은 별도다. `src/audio/graph.js:248-264,745-770`, `Private/Audio/S2CDomeDsp.cpp:296-343`, `Private/Audio/Tests/S2CAudioTests.cpp:111-192`.
- 소프트웨어 시계 검증은 동일한 생성기·서브시스템에 합성한 QPC 타임라인을 사용한다. 실제 WASAPI 루프백 지연, 게임 창의 파일 대화상자 실동작, 맵 전환 중 재생, 패키징된 게임의 IR 경로 및 샘플레이트별 기기 출력은 후속 통합 검증 대상이다. 물리적 청취 위치 ±5 ms 달성 여부는 대상 장치의 보정과 측정으로 확인한다. `Private/Audio/Tests/S2CAudioTests.cpp:201-268`, `docs/ue5/audio-ue/UE58_RUNTIME_AUDIO_DESIGN.md:788-806`.
