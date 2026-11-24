# Codex 작업 안내 (약 1시간 30분): UE 앱 UI를 웹 디자인 그대로

2026-11-24 · Claude Code 작성. 아래 "프롬프트" 블록을 Codex에 그대로 붙여 넣으면 된다.

## 사용자 요구

- 웹 앱의 **베뉴 선택창, 노래 선택창, 상/하단바 UI를 UE 앱에 넣는다.**
- 사용자 지시: **"UI 디자인은 웹 그대로 옮겨줘. 지금 좀 많이 다른데."**
- 노래 선택창만 데스크톱용으로 바꾼다.
  - 스캔 폴더를 미리 지정해 두면 아티스트 → 앨범 → 트랙으로 정렬된다.
  - 거기서 트랙을 골라 순서를 정한다.

## 지금 상태 (작동함, 디자인만 웹과 다름)

| 파일 | 상태 |
| --- | --- |
| `ue5/Source/Song2Concert/Public/App/S2CLibrary.h`, `Private/App/S2CLibrary.cpp` | **완료.** 아래 "라이브러리 API" 참고 |
| `Public/App/S2CVenues.h`, `Private/App/S2CVenues.cpp` | **완료.** `Content/NonAssets/Venues/*.json`(웹 `docs/ue5/export-venue-ui-data.mjs`로 생성)에서 베뉴 7곳과 돔 좌석 41,896석을 읽는다. 좌석 → 눈 위치는 walk.js와 같다 |
| `Show/S2CShowDirector.*` | 아래 "디렉터 API" 참고. `HandleKeys`: O 노래 창, V 베뉴 창, Esc 닫기, Space 재생/일시정지, N 다음 곡, ←/→ 5초, L 응원봉/휴대폰 |
| `Private/App/SS2CHud.cpp` | **1차 HUD.** 기능은 모두 되지만 디자인이 웹과 다르다. **이 파일을 웹 디자인대로 다시 쓰는 것이 이번 작업이다.** `Public/App/S2CHud.h`의 API(`CreateHud`, `DestroyHud`, `ToggleHudPanel`, `OpenHudPanel`, `EHudPanel`)는 유지한다 |
| `Private/App/S2CUiStyle.h/.cpp` | **준비됨, 아직 안 씀.** 웹 글꼴, Tailwind 색, 브러시, 버튼·행·스크롤·입력·셀렉트 스타일. 크기는 CSS px로 받는다(1920×1080에서 1:1) |
| `Private/App/S2CUiWidgets.h/.cpp` | **준비됨, 아직 안 씀.** 웹과 같은 1 px 슬라이더 `SS2CLineSlider`, 로고·효과 램프 아이콘 `SS2CMark`, 돔 블록 지도 `SS2CDomeMap`(DomeBlockMap.jsx: 층별 블록, 무대, 선택 블록 강조, 좌석 점, 휠·더블클릭 확대, 드래그 이동, 클릭 선택) |
| `Content/NonAssets/Fonts/*.ttf` | 웹 글꼴: Inter Tight 200–700(+이탤릭 200/300), JetBrains Mono 300/400/500, Instrument Serif. 출처 Google Fonts, OFL. 한글은 Windows 맑은 고딕, 기호(⏮ ⏭ ⏸ ✕)는 Segoe UI Symbol로 대체된다. Chrome on Windows와 같은 체인이다 |

빌드: `Song2Concert.Build.cs`에 `bUseUnity = false`(유니티 묶음에서 Audio 파일끼리 C4459 오류가 났다). 의존성 `ImageWrapper`, `Json`은 추가돼 있다.

### 라이브러리 API (`US2CLibrarySubsystem`, GameInstance 서브시스템)

- 폴더
  - `GetFolders()`, `AddFolderWithDialog()`(Windows 폴더 선택), `AddFolder(path)`, `RemoveFolder(i)`, `Rescan()`
  - `IsScanning()`, `GetTracks()`: 아티스트 > 앨범 > 디스크 > 트랙 > 제목 순으로 정렬. 앨범 아티스트가 있으면 그것이 Artist다
- 큐(0번 행 = 재생 중; 끝난 곡은 앞에서 빠지고, 곡이 끝나면 다음 곡을 자동 재생한다)
  - `GetQueue()`, `Enqueue(tracks)`, `PlayNow(tracks)`, `JumpTo(i)`
  - `Move(i, ±1)`, `MoveTo(from, to)`, `Remove(i)`, `ClearUpcoming()`, `SetUpcoming(tracks)`
  - `Next()`, `Restart()`, `PlayPause()`
- 이벤트 `OnLibraryChanged`, `OnQueueChanged`. 폴더와 큐는 `Saved/S2CLibrary.json`에 저장된다.

### 디렉터 API (`AS2CShowDirector`, HUD는 `TWeakObjectPtr`로 가진다)

- 곡: `CurrentTitle`, `CurrentArtist`, `CurrentAlbum`
- 좌석: `SeatBlock`, `SeatRow`, `SeatNum`, `MoveToSeat(block, row, num)`
- 조명 데스크(LightPanel.jsx): `CallPart(i)`(−1 = AUTO; i는 PARTS 순서 intro..interlude), `GetCalledPart()`, `GetLivePart()`, `Hit()`
- 그 밖: `IsPhones()`, `SetPhones(b)`(Stick / Flash), `SetEffects(b)`, `GetEffects()`(TopBar 효과 램프), `IsPlaying()`
- 오디오(`US2CAudioSubsystem`): `GetPlaybackState()`, `Seek`, `Play`, `Pause`, `SetWetPercent`, `SetVolume`, `IsLiveTrack()`. LIVE 수동 전환 API는 없으니 표시만 한다

## 웹 기준 (그대로 옮길 것)

원본 컴포넌트(읽기 전용): `src/components/TopBar.jsx`, `BottomTransport.jsx`, `Panels.jsx`, `QueuePanel.jsx`, `LightPanel.jsx`, `SoundInfo.jsx`, `Modals.jsx`(Modal, VenuePicker, FilePicker), `DomeBlockMap.jsx`.

기준 캡처는 `.ue5-local/captures/ui/web-ui-dome.png`(메인)와 `web-ui-venue.png`(베뉴 창)이다. 새로 찍으려면 `node docs/ue5/capture-web-show.mjs` 또는 `web-dome-session.mjs`의 `openDome`을 쓴다.

Tailwind 값은 CSS px다. `S2CUi::Font(face, px, weight, trackingEm)`, `S2CUi::Srgb(0xRRGGBB, alpha)`를 쓴다.

색:

| 이름 | 값 |
| --- | --- |
| neutral-200 | #e5e5e5 |
| neutral-300 | #d4d4d4 |
| neutral-400 | #a3a3a3 |
| neutral-500 | #737373 |
| neutral-600 | #525252 |
| neutral-700 | #404040 |
| accent | #ff9745 |
| cream | #f3ecdc |
| 패널 | #0a0a0a |

| 부분 | 웹 사양 |
| --- | --- |
| 상단바 | 화면 위 전체 폭. px 40, pt 24, pb 16. bg black/40 + 블러(SBackgroundBlur), 아래 테두리 white/5. 모노 13 px, tracking 0.2em, 대문자, neutral-500.<br>왼쪽: 로고 22 px(`SS2CMark Brand`), 12 px 띄워 "SONG2CONCERT" neutral-300, 이어서 "v1.0" neutral-600.<br>정확히 가운데: [FILE(neutral-500) · 곡 제목(Inter Tight 15 px, neutral-200, 대소문자 그대로) · ▾(neutral-600)] 버튼(px 12, py 6, 간격 8, hover white/5 둥근 모서리), 구분선 1×12 white/15, [VENUE · Dome · ▾] 버튼.<br>오른쪽(간격 16): 효과 램프 17 px(켜짐 accent, 꺼짐 neutral-600, p 6), "?" 24 px 원(테두리 accent/60, hover 시 accent 채움) |
| 왼쪽 정보 | top 100, left 40, 최대 폭 280. 모노 12, tracking 0.2em, 대문자, neutral-500.<br>"VENUE" neutral-300 / "Dome" Inter Tight 300 34 px 흰색, tracking-tight, mt 4 / 좌석 버튼 mt 8: 테두리 white/15, bg black/50, px 10, py 4, 11 px, tracking 0.15em, neutral-300. 블록은 accent, 이어서 "ROW 6 · SEAT 4" |
| 오른쪽 정보 | top 100, right 40, 오른쪽 정렬, 최대 폭 300.<br>"PLAYING" neutral-300 / 제목 Inter Tight 300 22 px 흰색, mt 4, 말줄임 / 앨범 12 px(대소문자 그대로) mt 6 / 아티스트 11 px neutral-600 mt 4.<br>곡이 없으면 제목 "no file loaded", 힌트 12 px |
| 큐 패널 | bottom 128, right 40, 폭 260. 머리 "▾ QUEUE"(10 px, tracking 0.3em, neutral-400)와 개수(neutral-600), 클릭하면 접힌다.<br>행: px 10, py 8, 왼쪽 테두리 2 px. 현재 곡은 accent 테두리, bg accent/10, ▶/⏸ accent. 나머지는 번호 neutral-600, 손잡이 ⋮⋮로 **드래그 재정렬**(STableRow OnDragDetected/OnAcceptDrop → `MoveTo`), 제목 Inter Tight 12 px neutral-300, hover 시 ✕(`Remove`), 클릭하면 `JumpTo` |
| 조명 데스크 | bottom 128, left 40, 폭 320. 머리 "▸ LIGHTING" + auto / 파트명(accent).<br>펼치면 bg black/50 + 블러, 테두리 white/10, p 10. 4열 그리드에 Intro..Outro 11개와 Hit(py 6, 10 px, tracking 0.18em, 대문자, 테두리 white/10, 오른쪽 위 8 px에 단축키).<br>상태별 모양: 호출 중 accent 테두리 + accent/20, AUTO일 때 현재 파트는 accent/50 + accent/10.<br>AUTO 버튼과 Stick/Flash 토글. 재생 중이 아니면 비활성이고 "PLAY A SONG TO CALL THE PARTS"(9 px, neutral-600).<br>키 1–9, 0, −는 파트, `는 AUTO. 디렉터 `HandleKeys`에 추가한다 |
| 하단바 | 아래 전체 폭. 위 테두리 white/10, px 40, py 24, 항목 간격 32. bg black/70 + 블러. 모노 13 px, tracking 0.2em, neutral-400.<br>⏮: 36 px 원, 테두리 white/25, 12 px 글자, `Restart`.<br>재생: 48 px 흰 원, 검은 ▶/⏸ 18 px.<br>⏭: 36 px 원, `Next`.<br>시간: 12 px, neutral-300, "00:00 / 00:00"(/는 neutral-600), 최소 폭 120.<br>탐색바: 남는 폭 전부, `SS2CLineSlider`(채움 accent, 손잡이 10 px accent).<br>DRY: 최소 폭 260. "DRY" neutral-500, 슬라이더(채움 white/40 → accent, 손잡이 8 px accent), "WET 62%" 폭 64 오른쪽 정렬.<br>LIVE: px 10, py 4, 테두리, 둥근 모서리, 11 px. 라이브 곡이면 accent, 아니면 white/20 + neutral-500.<br>볼륨: 최소 폭 160. ◉ / ◗ / ✕ 음소거 토글, "VOL", 슬라이더(채움 white/60, 손잡이 8 px white/80), 값 폭 32.<br>**EXPORT FLAC은 넣지 않는다**(사용자 지시) |
| 모달 틀 | 전체 화면 bg black/70 + 블러. 상자 #0a0a0a, 테두리 white/15, 최대 폭 1200, 최대 높이 88vh.<br>머리: px 32, py 20, 아래 테두리 white/10. 제목 Inter Tight 300 26 px 흰색. 닫기는 36 px 사각 테두리 white/20, ✕ neutral-400.<br>본문 p 32. 바깥을 클릭하면 닫힌다 |
| 베뉴 창 | 2열: 260 px 목록 + 나머지, 간격 28.<br>목록 행(간격 6): 테두리 px 12, py 10. 선택 시 accent 테두리 + accent/10, 아니면 white/10. 현재 베뉴는 ● 9 px accent, 이름 Inter Tight 17 px(선택 시 흰색, 아니면 neutral-300), 수용 인원 11 px neutral-500 오른쪽. 그 아래 크기 막대(ml 16, mt 6, 높이 3, bg white/6; 채움 폭 = log10(n/100)/3, 0.06–1; 선택 시 accent, 아니면 white/25).<br>**돔 외 베뉴는 UE에 없다.** 목록에는 두되 들어갈 수 없게 하고(ENTER 자리에 "NOT IN UE YET"), 지도 자리는 빈 판으로 둔다.<br>오른쪽: 이름 Inter Tight 300 28 px. 그 아래 지도 3:4, 높이 min(460, 88vh−260), bg black, 테두리 white/10. `SS2CDomeMap`에 층 탭(1F / BALCONY / 2F, 9 px, 선택 시 accent/25), +/− 확대 버튼(오른쪽 아래 28 px), hover한 블록 이름을 표시한다.<br>정보 열(최소 240): type(10 px, tracking 0.3em, neutral-500), capacity(11 px neutral-400), GENERAL / 360 토글(360은 비활성), 좌석 상자(테두리 white/15, bg white/2, p 12).<br>좌석 상자: "SEAT · BLOCK / ROW / NO." 9 px와 선택 좌석 accent 11 px. 셀렉트 3개(`S2CUi::Select()`, 블록은 DOME_TIERS 그룹 머리 포함), 사실 2×2(gap 1 px white/10, 칸 #0a0a0a, px 12, py 10, 키 9 px tracking 0.3em neutral-600, 값 13 px neutral-200).<br>버튼(w-full, py 12, 11 px, tracking 0.25em): 지금 좌석이면 "STAY"(테두리 white/20), 아니면 "ENTER →"(accent 채움, 검은 글자) → `MoveToSeat`.<br>지도에서 블록을 클릭하면 블록 셀렉트가 바뀐다 |
| 노래 창 | **FilePicker 스타일, 구조는 바꿈.**<br>머리 "Add music"(20 px). 3칸: 왼쪽 300 px(아래 테두리 white/10) / 가운데 라이브러리 / 오른쪽 "RUNNING ORDER".<br>왼쪽: 점선 2 px white/20(hover accent) 상자. "↓ ADD FOLDER" accent 10 px tracking 0.3em, "or click to choose a music folder" Inter Tight 300 17 px. 클릭하면 `AddFolderWithDialog`. 그 아래 폴더 목록(✕ 제거), RESCAN, "N TRACKS" / "SCANNING…".<br>가운데: 검색 입력(`S2CUi::Input()`), 아티스트 > 앨범 > 트랙 트리. 행은 px 12, py 8, 아래 테두리 white/6, 아티스트 Inter Tight 14 흰색, 앨범 13 neutral-200, 트랙 13 neutral-300. 오른쪽 + 버튼을 누르면 실행 순서에 NEW로 붙는다. 트랙 더블클릭도 같다.<br>오른쪽(FilePicker의 목록과 같음): NOW 행 고정(accent/10), 행마다 손잡이 ⋮⋮로 드래그 재정렬, 36 px 아트 칸(white/10), 제목 Inter Tight 14 흰색, 부제 12 neutral-500, NOW 태그(accent 채움 9 px) 또는 NEW 태그(accent 테두리), ✕.<br>**닫으면 아무것도 바뀌지 않는다.** 아래 버튼(px 16, py 12, 위 테두리 white/10)을 눌러야 적용된다: "{n} new" / "Add to queue"(quiet) → `SetUpcoming` / "Play now" 또는 "Play"(primary, accent) → 새 곡 중 첫 곡부터 `PlayNow` / 새 곡이 없으면 "Done" |
| ? 팝오버 | SoundInfo.jsx처럼 상단바 오른쪽 아래(mt 12) 400 px. bg #0a0a0a/95, 테두리 white/15, p 20. "SOUND" 머리, 돔 음향 사실(RT60 등 `S2CVenues`), 키보드 단축키 목록 |

## 확인 방법

```powershell
$wt = 'C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session'
$ue = 'C:\Program Files\Epic Games\UE_5.8'
# 빌드 (약 1–2분)
& "$ue\Engine\Build\BatchFiles\Build.bat" Song2ConcertEditor Win64 Development "-Project=$wt\ue5\Song2Concert.uproject" -WaitMutex
# 테스트 라이브러리(이미 있으면 생략): .ue5-local\test-library
& "$wt\ue5\scripts\make_test_library.ps1"
# 패키지 (약 4분) 후 1920x1080 캡처. 패널: -S2CPanel=library|venue|help, 좌석: -S2CSeat=B13-27-241
& "$wt\ue5\scripts\Package-Win64.ps1" -EngineRoot $ue
& "$wt\ue5\scripts\Run-Packaged.ps1" -Seconds 25 -ResX 1920 -ResY 1080 -ExecCmds '' -ExtraArgs @("-S2CLibraryFolder=$wt\.ue5-local\test-library", '-S2CEnqueueAll', '-S2CPanel=library')
& "$wt\ue5\scripts\Run-Packaged.ps1" -Seconds 25 -ResX 1920 -ResY 1080 -ExecCmds '' -ExtraArgs @('-S2CPanel=venue')
& "$wt\ue5\scripts\Run-Packaged.ps1" -Seconds 30 -ResX 1920 -ResY 1080 -ExecCmds '' -ExtraArgs @("-S2CPlay=$wt\.ue5-local\test-audio\tagged-ko.wav")
# 자동화 7개 (SongMapVectors, Decode, Equalizer1kHz, PlaybackClock, TrueStereoImpulse, Palette, TrackMeta)
& "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$wt\ue5\Song2Concert.uproject" -ExecCmds="Automation RunTests Song2Concert; Quit" -unattended -nop4 -nosplash -nullrhi -stdout
```

`.ue5-local\runs\<시각>\printwindow.png`를 웹 기준(`.ue5-local\captures\ui\web-ui-*.png`)과 나란히 놓고 비교한다. 1920×1080에서 위치·크기·색·글꼴이 같아야 한다.

## 프롬프트 (Codex에 그대로 붙여 넣기)

```text
작업 폴더: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session
Unreal Engine 5.8.4 C++ 프로젝트 ue5/Song2Concert.uproject 의 앱 UI(Slate)를 웹 앱 디자인 그대로 다시 만드세요.
사용자 지시: "UI 디자인은 웹 그대로 옮겨줘. 지금 좀 많이 다른데." 작업 시간은 약 1시간 30분입니다.

먼저 읽을 것: docs/ue5/CODEX-HANDOFF-UI.md (현재 상태, API, 컴포넌트별 웹 사양 표, 확인 명령)
웹 원본(읽기 전용): src/components/TopBar.jsx, BottomTransport.jsx, Panels.jsx, QueuePanel.jsx, LightPanel.jsx, SoundInfo.jsx, Modals.jsx, DomeBlockMap.jsx
기준 캡처: .ue5-local/captures/ui/web-ui-dome.png, web-ui-venue.png

할 일
1) ue5/Source/Song2Concert/Private/App/SS2CHud.cpp 를 웹 컴포넌트 구조대로 다시 쓰세요. 이미 만든 S2CUiStyle(웹 글꼴·색·스타일, CSS px 단위)과
   S2CUiWidgets(SS2CLineSlider, SS2CMark, SS2CDomeMap)를 쓰고, Public/App/S2CHud.h 의 API는 유지하세요.
   우선순위: 상단바 → 하단바 → 좌우 정보 → 큐 패널(드래그 재정렬) → 베뉴 창(돔 블록 지도 포함) → 노래 창(스캔 폴더/라이브러리 트리/실행 순서, 버튼으로만 적용) → 조명 데스크 → ? 팝오버.
2) 노래 창은 안내서의 "노래 창" 사양대로: 웹 FilePicker 모양을 유지하되 스캔 폴더 + 아티스트>앨범>트랙 라이브러리에서 골라 실행 순서를 정합니다.
3) 조명 데스크 키(1–9, 0, - 파트, ` AUTO)를 Show/S2CShowDirector.cpp HandleKeys 에 추가하세요(디렉터 API: CallPart/Hit/SetPhones/SetEffects).
4) 1920x1080 패키지 캡처를 웹 기준과 나란히 비교하고, 다른 곳을 고치세요. 각 단계마다 빌드가 통과해야 합니다.

수정해도 되는 곳: ue5/Source/Song2Concert/Private/App/**, Public/App/**, Show/S2CShowDirector.h/.cpp(키 처리와 HUD 연결만), 새 문서 docs/ue5/UI_CODEX.md, ue5/scripts 의 새 스크립트.
수정 금지: src/ (웹), Audio/, Analysis/, 조명 로직(S2CWebRig, DriveBeams 등), Song2Concert.Build.cs, .uproject, Content 에셋. git commit/push 금지.
UnrealEditor GUI는 띄우지 말고 안내서의 커맨드렛·빌드·패키지·캡처 명령만 쓰세요. 개인 음원 파일은 쓰지 마세요(.ue5-local/test-library, test-audio만).
자동화 테스트 7개(Automation RunTests Song2Concert)가 계속 통과해야 합니다.

결과 형식(사용자에게 그대로 전달)
1) 바꾼 파일 목록 2) 웹/UE 나란히 비교 캡처 경로와 부분별로 같아진 점·남은 차이
3) 빌드·자동화 결과 4) 못 한 것과 다음에 할 일
```
