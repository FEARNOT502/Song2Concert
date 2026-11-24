# UE5 포팅 2차 병렬 작업: Codex·Antigravity

2026-11-23 · Claude Code가 작성. 1차 작업(A–E)은 `PARALLEL-PROMPTS.md`에 있고 모두 끝났다.

## 지금 상태와 분담

`ue5/`가 C++ 프로젝트가 되었다. 모듈 `Song2Concert`에서 게임·에디터 타깃 빌드가 모두 통과했다. 에디터 빌드를 위해 .NET Framework 4.8.1 Developer Pack을 설치했다.

| 누가 | 하는 일 | 쓰는 위치 (이 밖은 건드리지 않음) |
| --- | --- | --- |
| **Claude Code** | 관객, 지붕 막·케이블 구조, 공연 조명 리그와 조명 컨트롤러, 재생 시계를 조명에 연결, 통합·패키징 | `ue5/Content/**`, `ue5/Config/**`, `ue5/scripts/**`, `ue5/Source/Song2Concert/*/Show/**`, `Song2Concert.Build.cs`, `.uproject`, `S2CPlaybackTypes.h` |
| **F. Codex** | 런타임 음원 재생: 파일 선택, FLAC/WAV 디코드, 도쿄 돔 신호 처리와 잔향, 재생 시계 | `ue5/Source/Song2Concert/Public/Audio/**`, `Private/Audio/**`, `ue5/Source/ThirdParty/dr_libs/**`, `ue5/Content/NonAssets/IR/**`, `docs/ue5/audio-impl/**` |
| **G. Antigravity** | 곡 분석(`songmap.js`)의 C++ 이식과 웹 대비 수치 검증 | `ue5/Source/Song2Concert/Public/Analysis/**`, `Private/Analysis/**`, `docs/ue5/analysis/**` |

공통 규칙은 다음과 같다.

- 웹 소스(`src/`, `public/`, `scripts/`)는 읽기만 한다. 특히 `src/audio/`는 절대 수정하지 않는다.
- git commit, push, 브랜치 변경은 하지 않는다.
- `Song2Concert.Build.cs`와 `.uproject`는 Claude Code만 고친다. 의존 모듈이 더 필요하면 결과 보고에 적는다.
- 빌드는 `"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" Song2Concert Win64 Development "-Project=C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\ue5\Song2Concert.uproject" -WaitMutex`(게임 타깃)를 쓴다. 에디터 타깃(`Song2ConcertEditor`)을 빌드할 때는 Claude Code가 에디터를 실행 중이면 DLL이 잠겨 링크가 실패할 수 있다. 그때는 1–2분 뒤 다시 시도한다.
- `UnrealEditor.exe`(GUI)는 띄우지 않는다.

이미 정해 둔 계약 `ue5/Source/Song2Concert/Public/S2CPlaybackTypes.h`(수정 금지)는 다음과 같다.

```cpp
USTRUCT(BlueprintType) struct FS2CPlaybackState {
  double SongTimeSeconds;   // 지금 청취자에게 들리는 위치(출력 지연 차감), 오디오 블록 사이에서도 매끄럽게 증가
  double DurationSeconds;
  bool   bPlaying;
  int32  SeekEpoch;         // 탐색·새 파일마다 +1
  FString FilePath;
};
```

---

## F. 런타임 음원 재생 구현 — Codex

입력: 워크트리 `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session`. 참고 문서 `docs/ue5/audio/TOKYO_DOME_AUDIO_SPEC.md`(웹 신호 경로·수치), `docs/ue5/audio-ue/UE58_RUNTIME_AUDIO_DESIGN.md`(UE 설계), IR `.ue5-local/export/ir/tokyo-dome-general.wav`.

```text
작업 폴더: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session
Unreal Engine 5.8.4 C++ 프로젝트 ue5/Song2Concert.uproject 의 모듈 Song2Concert 에 "사용자가 고른 FLAC/WAV를 웹 버전과 같은
도쿄 돔 음향으로 재생하고, 조명이 따라갈 재생 시계를 내보내는" 런타임 오디오를 구현하세요.

먼저 읽을 것: docs/ue5/PARALLEL-PROMPTS-2.md(분담·규칙), docs/ue5/audio/TOKYO_DOME_AUDIO_SPEC.md(웹 신호 경로와 수치, 근거 줄 번호),
docs/ue5/audio-ue/UE58_RUNTIME_AUDIO_DESIGN.md(UE 5.8 설계), ue5/Source/Song2Concert/Public/S2CPlaybackTypes.h(수정 금지 계약),
ue5/Source/Song2Concert/Song2Concert.Build.cs(수정 금지; 이미 AudioMixer, AudioExtensions, SignalProcessing, Synthesis,
ApplicationCore, Slate, SlateCore, Ole32.lib, Shell32.lib 와 ../ThirdParty 포함 경로가 있음).

쓸 수 있는 위치: ue5/Source/Song2Concert/Public/Audio/**, ue5/Source/Song2Concert/Private/Audio/**, ue5/Source/ThirdParty/dr_libs/**,
ue5/Content/NonAssets/IR/**, docs/ue5/audio-impl/**. 그 밖은 수정 금지(src/audio 포함). git commit/push 금지. UnrealEditor GUI 실행 금지.

구현할 것
1) UGameInstanceSubsystem 파생 US2CAudioSubsystem (Public/Audio/S2CAudioSubsystem.h). BlueprintCallable:
   - bool OpenAudioFileDialog(FString& OutPath)            // Win32 IFileOpenDialog, *.flac;*.wav, 게임 창을 owner로
   - bool LoadAndPlay(const FString& Path)                 // 백그라운드 디코드 후 재생 시작
   - void Play(); void Pause(); void Seek(double Seconds); void SetWetPercent(float P /*기본 62*/); void SetVolume(float V /*기본 0.85*/)
   - FS2CPlaybackState GetPlaybackState() const            // 게임 스레드에서 매 프레임 호출, ±5 ms 목표
   - bool GetAnalysisPcm(TArray<float>& OutMono, int32& OutSampleRate) const  // 곡 분석용 22050 Hz 모노(채널 평균)
   - BlueprintAssignable OnSongLoaded(FString Path, double DurationSeconds), OnPlaybackError(FString Message)
2) 디코드: dr_flac.h, dr_wav.h(github.com/mackron/dr_libs, 라이선스 파일 함께, 받은 커밋 SHA 기록)를 ue5/Source/ThirdParty/dr_libs 에 둔다.
   16/24/32-bit, 44.1–192 kHz, 모노/스테레오. 48 kHz 스테레오 float로 변환(대역 제한 후 리샘플; 엔진 SignalProcessing의 리샘플러를
   쓰거나 직접 구현하되 품질 근거를 문서에 적기). 분석용 22050 Hz 모노도 함께 만든다.
3) 재생: ISoundGenerator + USynthComponent(또는 설계 문서의 권장안). 렌더 스레드 샘플 카운터 + FPlatformTime::Cycles64 보간 시계.
   OutputLatencyOffsetSec 기본값을 두고 근거를 문서에 적는다. Pause/Resume/Seek 즉시 반영, SeekEpoch 증가.
4) 도쿄 돔 신호 처리: TOKYO_DOME_AUDIO_SPEC.md의 "UE로 옮길 수치" 표를 그대로 구현한다(입력 트림·HP·공기 EQ, 트랜지언트,
   센터 보컬, Dry M/S, Wet EQ, Wet 레벨식, 합산 버스, glue, tanh, 리미터). 각 블록에 웹 근거 파일:줄 주석.
   잔향: Audio::FConvolutionReverb true-stereo 4ch(채널 순서 L→L, L→R, R→L, R→R), NormalizationVolume을 반드시 명시
   (엔진 기본값 -24, Synthesis/Public/ConvolutionReverb.h:44). IR은 .ue5-local/export/ir/tokyo-dome-general.wav 를
   ue5/Content/NonAssets/IR/tokyo-dome-general.wav 로 복사해 FPaths::ProjectContentDir() 기준으로 읽는다(패키징 포함은 Claude Code가 설정).
5) 검증(필수):
   - 게임 타깃 빌드 통과(위 Build.bat 명령).
   - 엔진 자동화 테스트(IMPLEMENT_SIMPLE_AUTOMATION_TEST, 이름 "Song2Concert.Audio.*")를 Private/Audio/Tests 에 작성:
     a) 생성한 16/24-bit WAV와 FLAC(테스트 안에서 만들거나 docs/ue5/audio-impl/fixtures 에 작은 파일) 디코드 샘플 일치
     b) L만 단위 임펄스 → 잔향 출력 L/R이 IR ch0/ch1과(지연·게인 보정 후) 일치, R만 → ch2/ch3
     c) 1 kHz 사인으로 각 EQ 단의 이득이 웹 수치와 ±0.2 dB 이내
     d) 재생 시계: Seek 후 첫 GetPlaybackState 값 오차, 10초 재생 동안 단조 증가와 오디오 프레임 카운트 대비 오차
   - 실행: 에디터 타깃 빌드 후
     "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" <uproject> -ExecCmds="Automation RunTests Song2Concert.Audio; Quit" -unattended -nullrhi -nop4 -nosplash -log
6) 문서 docs/ue5/audio-impl/AUDIO_IMPL.md(한국어): 구조, 웹 수치와의 대응표(파일:줄), 테스트 결과, 남은 차이와 미확인.

결과 형식(사용자에게 그대로 전달)
1) 만든·바꾼 파일 목록 2) 게임·에디터 빌드 출력 마지막 10줄 3) 자동화 테스트 결과 전체(통과/실패와 수치)
4) Claude Code에 요청할 것(Build.cs 의존 추가, 패키징 스테이징 등) 5) 미확인 항목
```

---

## G. 곡 분석(songmap) C++ 이식 — Antigravity

입력: 같은 워크트리. 참고 `docs/ue5/lighting/LIGHT_SYNC_SPEC.md` §2(분석 데이터 계약).

```text
작업 폴더: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session
웹 앱의 곡 분석 src/three/songmap.js 의 analyzeSong(x, sr, opts)(약 764행)을 Unreal Engine 5.8 C++ 모듈 Song2Concert 로 이식하고,
같은 입력에서 웹과 같은 결과가 나오는지 수치로 검증하세요. 조명이 이 결과(비트, 마디 첫 박, 킥, 비트 에너지, 섹션)를 따라 움직입니다.

먼저 읽을 것: docs/ue5/PARALLEL-PROMPTS-2.md(분담·규칙), docs/ue5/lighting/LIGHT_SYNC_SPEC.md §2, src/three/songmap.js 전체,
src/three/songmap.worker.js, src/songMap.js(브라우저가 22050 Hz 모노 PCM을 만드는 부분).

쓸 수 있는 위치: ue5/Source/Song2Concert/Public/Analysis/**, ue5/Source/Song2Concert/Private/Analysis/**, docs/ue5/analysis/**.
그 밖은 수정 금지(src/ 포함). git commit/push 금지. UnrealEditor GUI 실행 금지. Song2Concert.Build.cs 수정 금지.

구현할 것
1) 엔진 독립 코어: Private/Analysis/S2CSongMapCore.h/.cpp — 표준 C++20만 사용(std::vector 등, UE 헤더 없음).
   analyzeSong과 같은 단계(FFT 2048/hop 512 Hann, 48 Mel, chroma, flux, 템포 추정, 비트·마디 추적, 킥, 비트 에너지, 섹션 분할·분류,
   peaks 1024)를 같은 상수와 순서로. 각 함수에 대응하는 songmap.js 줄 번호 주석. 난수나 정렬 안정성 차이가 결과를 바꾸면 웹과 같게 맞출 것.
2) UE 래퍼: Public/Analysis/S2CSongMap.h — USTRUCT(BlueprintType) FS2CSongMap {Version, Duration, Bpm, Beats, Downbeats, Kicks,
   Energy(비트별), Sections(Start, End, Kind 문자열, Energy, Group 등 웹 출력 필드 전부), Peaks}와
   UCLASS UBlueprintFunctionLibrary US2CSongMapLibrary::AnalyzeSong(const TArray<float>& Mono, int32 SampleRate, FS2CSongMap& Out),
   그리고 LIGHT 매핑(songmap.js 758행)을 돌려주는 함수.
3) 기준 데이터: docs/ue5/analysis/make-songmap-vectors.mjs — node에서 src/three/songmap.js 의 analyzeSong을 직접 import해
   합성 테스트 신호 5개 이상을 22050 Hz로 만들어 분석 결과 JSON과 입력 PCM(float32 .raw)을 docs/ue5/analysis/vectors/ 에 저장.
   신호 예: 120 BPM 킥·스네어 루프, 93 BPM 스윙, 템포 변화 없음+조용한 인트로·큰 코러스·브리지 구조(합성 음원), 무음/아주 짧은 곡(축약 경로),
   140 BPM 4분 길이. 개인 음원 파일은 사용하지 말 것.
4) 비교 하니스: docs/ue5/analysis/songmap_compare.cpp — S2CSongMapCore.cpp만 링크해 cl.exe(MSVC 14.44, 설치 확인됨:
   "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat")로 빌드, 각 벡터를 분석해
   웹 JSON과 비교: bpm 동일(소수 둘째 자리), beats/downbeats/kicks 원소별 |차| ≤ 1 ms 그리고 개수 동일, energy |차| ≤ 1e-3,
   섹션 개수·종류·경계 |차| ≤ 1 ms. 불일치는 원인과 함께 보고.
5) UE 빌드: 위 Build.bat 게임 타깃 통과. 가능하면 자동화 테스트 "Song2Concert.Analysis.*"로 벡터 1개를 UE 안에서도 확인.
6) 문서 docs/ue5/analysis/SONGMAP_PORT.md(한국어): 단계별 대응표(파일:줄), 비교 결과 표, 남은 차이.

결과 형식(사용자에게 그대로 전달)
1) 만든 파일 목록 2) make-songmap-vectors.mjs 와 songmap_compare 실행 전체 출력 3) UE 빌드 출력 마지막 10줄(+자동화 테스트 결과)
4) Claude Code에 요청할 것 5) 미확인 항목
```
