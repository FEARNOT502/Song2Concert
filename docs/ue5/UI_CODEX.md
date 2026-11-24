# 도쿄 돔 Slate UI 웹 이식

## 변경 범위

- `Private/App/SS2CHud.cpp`에 웹 상단바, 하단바, 좌우 정보, 큐, 베뉴와 노래 창, 조명 데스크, 도움말을 구성했다. `S2CUiStyle`과 `S2CUiWidgets`의 스타일과 위젯을 재사용했다.
- `Private/App/S2CUiStyle.cpp`에서 CSS em 자간을 Slate의 포인트 기준으로 환산했다. 상단 선택기 400과 제목 300 등 웹의 요소별 굵기를 적용했다.
- `Private/App/S2CUiWidgets.cpp`에서 돔 블록 지도 폴리라인을 닫을 때 같은 배열의 원소를 참조한 채 추가하던 코드를 수정했다. 첫 패키지에서 베뉴 창을 열 때 발생한 배열 별칭 assertion의 원인이었다.
- `Private/Show/S2CShowDirector.cpp`의 `HandleKeys`에서 재생 중 1–9, 0, -로 파트를 선택하고 백틱으로 AUTO에 복귀한다. 모달이 열려 있으면 쇼 단축키를 처리하지 않는다.
- `ue5/scripts/Capture-WebStyleUi.ps1`은 패키지의 게임 창을 캡처하고 웹 기준과 좌우로 합친다.

노래 창은 스캔 폴더와 아티스트 → 앨범 → 트랙 트리를 제공한다. 실행 순서 편집은 임시 상태에 저장하고 재생 또는 적용 버튼에서 반영한다. 재생 중 큐가 변경되면 기존 큐를 덮어쓰지 않도록 새로 추가한 항목을 현재 큐에 병합한다.

## 빌드와 재현

```powershell
$ue = 'C:\Program Files\Epic Games\UE_5.8'
$project = (Resolve-Path 'ue5/Song2Concert.uproject').Path
& "$ue\Engine\Build\BatchFiles\Build.bat" Song2ConcertEditor Win64 Development "-Project=$project" -WaitMutex
& "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$project" '-ExecCmds=Automation RunTests Song2Concert; Quit' -unattended -nop4 -nosplash -nullrhi -stdout
& .\ue5\scripts\Package-Win64.ps1 -EngineRoot $ue
& .\ue5\scripts\Capture-WebStyleUi.ps1 -Executable '.ue5-local/packages/20261124-220043-113-12900/Windows/Song2Concert.exe'
```

Win64 Development 패키지 `20261124-220043-113-12900`에서 Editor/Win64 타깃과 cook이 성공했다. UAT 로그는 `.ue5-local/logs/20261124-220043-113-12900/build-cook-run.log`에 있다.

자동화 `Song2Concert` 그룹은 SongMapVectors, Decode, Equalizer1kHz, PlaybackClock, TrueStereoImpulse, Palette, TrackMeta 모두 Success였다. 종료 코드는 0이다. 시작 구간의 `LogAutomationTest: Error: Condition failed` 메시지는 명명된 7개 테스트가 시작되기 전에 출력됐다. 세부 로그는 `.ue5-local/captures/ui/automation-ui-final-keys.log`에 있다.

## 캡처 기준

웹과 UE의 원본은 각각 1920×1080이다. 비교 이미지는 웹이 왼쪽, UE가 오른쪽이다. 게임 창의 DPI와 운영체제 크기 조정을 피하기 위해 패키지 실행 후 `r.SetRes 1920x1080w`를 적용한다.

- `.ue5-local/captures/ui/compare-slate-dome.png` — 상단바의 브랜드와 중앙 선택기, 양쪽 정보, 하단 트랜스포트 순서를 대조한다. UE의 음원 선택은 폴더 라이브러리를 열며, 3D 장면 노출, 브라우저 진단 표시와 EXPORT FLAC 자리 때문에 일부 폭이 다르다.
- `.ue5-local/captures/ui/compare-slate-venue.png` — 창 외곽, 260px 베뉴 목록, 345×460 지도와 좌석 컨트롤을 대조한다. UE에서는 도쿄 돔 GENERAL만 입장할 수 있다. 좌석 사실표의 시작점은 웹보다 약 14px 위이고, 두 렌더러의 모달 배경 블러와 문자 래스터라이징에 차이가 보인다.

## 창별 입력 검증

패키지에서 테스트 폴더의 6개 곡만 사용했다. 프로필과 로그는 `.ue5-local/captures/ui/window-check-20261124-215758`에 있다.

| 화면 | 직접 확인한 결과 |
| --- | --- |
| 기본 HUD | 음악 창을 닫았을 때 빈 상태로 복귀했다. 재생을 적용한 뒤 곡 제목과 재생 시간이 갱신됐다. |
| 베뉴 | 상단 VENUE가 모달을 열었다. BALCONY를 선택하자 지도와 층 강조가 바뀌었다. |
| 노래 창 | O로 열고 아티스트의 앨범을 펼쳤다. +로 3곡을 임시 추가했다. 닫고 다시 열 때 임시 목록은 비어 있었다. Play를 눌렀을 때만 큐와 플레이어에 세 곡이 반영됐다. |
| 큐 | 실행 순서와 하단 큐에서 각각 두 대기곡을 드래그로 바꿨다. 하단 큐에서 현재 곡은 유지됐고, 변경된 순서는 프로필의 `Saved/S2CLibrary.json`에도 기록됐다. |
| 조명 | 재생 중 데스크를 열고 1로 INTRO를 호출했다. 초기 패키지에서 백틱이 개발 콘솔에 소비되는 문제를 재현했고 HUD 생성 시 패키지의 콘솔 단축키에서 백틱을 제거했다. |
| 도움말 | ? 버튼으로 SOUND 팝오버를 열고 RT60과 키 목록을 확인했다. |

## 남은 확인

- 여러 해상도에서 모달 높이와 스크롤을 대조한다. 제공된 웹 캡처는 기본 HUD와 베뉴 창 두 장이다.
- 노래 창의 아트 칸은 자리 표시를 사용한다. 블록 드롭다운의 층별 그룹 머리와 일부 hover 상태는 추가 비교가 필요하다.

## 클로드 인계 시점

- 실제 창에서 검증한 패키지는 `20261124-214629-518-30084`이다. 기본 HUD, 베뉴, 도움말, 라이브러리 적용·취소, 큐 드래그, 조명 데스크의 1 → INTRO를 확인했다.
- 백틱과 개발 콘솔 충돌을 수정한 `20261124-220043-113-12900` 패키징 및 기본 HUD/베뉴 비교 캡처가 백그라운드에서 진행 중이었다. 해당 소스의 에디터 자동화 7개는 모두 통과했다. 최신 빌드 로그와 `capture-ui-final-keys.log`를 확인한다.
- 탐색바 채움이 손잡이 뒤까지 보이던 문제는 그라데이션 종점을 현재 값으로 제한해 수정했다. 이 수정까지 포함하는 다음 패키징은 앞선 패키징이 끝난 뒤 시작하도록 실행했다. 최신 `.ue5-local/logs` 디렉터리에서 결과를 확인한다.
- 최신 실행 파일에서 테스트 WAV를 재생하며 조명 데스크를 열어 1 → INTRO → 백틱 → AUTO 순서를 확인한다. 재생 중 탐색바의 색이 손잡이까지만 채워지는지도 확인한다.
- 픽셀 단위로 남은 차이는 좌석 사실표의 세로 위치, 작은 글자의 렌더링과 일부 hover 상태다. 라이브러리 아트는 자리 표시이고 베뉴 블록 드롭다운의 층별 머리는 아직 없다.
- 웹 소스와 Content 에셋은 읽기 전용으로 유지한다. UnrealEditor GUI, 개인 음원 및 git commit/push는 사용하지 않는다.

## 클로드 작업 결과 (2026-11-24 23:20)

### 인계 항목 확인

- `20261124-220531-786-11392` 패키징은 ExitCode 0으로 끝났다. 탐색바 그라데이션 수정(`S2CUiWidgets.cpp`)이 포함됐다.
- 테스트 WAV를 재생하는 패키지 창에 실제 키 입력을 보내는 `ue5/scripts/Test-DeskKeys.ps1`을 추가했다. 게임 창이 포그라운드일 때만 입력을 보낸다. 새로 포커스를 받은 창의 첫 클릭은 뷰포트가 소비하므로 앞에 클릭을 한 번 더 둔다.
- 1 → INTRO → 백틱 → AUTO: AUTO에서는 곡의 현재 파트(VERSE)가 켜진다. 1을 누르면 제목이 INTRO로 바뀌고 INTRO 칸에 accent 테두리가 생긴다. 백틱을 누르면 AUTO로 돌아가 VERSE가 다시 켜진다. 최종 패키지에서 다시 확인했다(`.ue5-local/captures/ui/keys-20261124-231619`).
- 탐색바: 세 장면 모두 주황 채움의 끝이 손잡이의 오른쪽 끝과 같다(채움 382–487, 손잡이 480–485). 그 뒤는 트랙 회색(38)이다. DRY 슬라이더도 손잡이에서 끝난다.

### 웹과 다르던 원인과 수정

- **줄 높이**: Tailwind preflight는 모든 글자에 line-height 1.5를 준다. Slate는 글꼴의 ascent+descent(Inter Tight 1.21, JetBrains Mono 1.32)만 쓴다. `SS2CHud.cpp`의 `Line()`은 글자를 px×1.5 높이의 상자 가운데에 놓는다. leading-tight와 leading-none에는 1.25와 1을 넘긴다. 웹 캡처의 좌석 상자(435–534), 사실표(551–667), 버튼(788–829)이 이 모델과 1px 안에서 맞는다. 사실표 값은 웹 583/641, UE 584/642로, 이전의 약 14px 차이가 1px로 줄었다.
- **자간**: Slate는 `trunc(LetterSpacing × pt / 1000)` 정수 px를 더하고 글자 폭도 px로 반올림한다. `S2CUi::Font`는 웹의 글자 간격에 가장 가까운 정수 px를 고른다. 모노는 폭의 반올림까지 보정한다. CSS는 마지막 글자 뒤에도 자간을 두므로 `Line()`이 그만큼 오른쪽 여백을 둔다. 자간은 부모 em에서 px로 계산되어 상속된다. 예를 들어 PLAYING 제목은 2.4px, 하단바 12px 글자는 2.6px다.
- **테두리와 패딩**: CSS 테두리는 패딩 바깥에 있다. 그래서 SBorder 패딩을 CSS 패딩보다 1 크게 잡았다. `SBorder`와 `SBackgroundBlur`의 기본 Padding 2px를 0으로 바꿨다. 상단바 브랜드가 2px 밀려 있던 원인이었다. 모달 상자 안쪽도 1px 들였다.
- **웹의 Tailwind 동작**: Tailwind 3.4는 `bg-[oklch(...)]/NN`과 `border-[oklch(...)]/NN`을 생성하지 않는다. 그래서 웹에는 선택 베뉴 행, GENERAL, 1F 탭, 조명 데스크의 채움이 없다. 해당 테두리는 preflight 기본색 gray-200(#e5e7eb)이다. 웹의 `?` 원은 (228,230,234)로 측정된다. UE도 브라우저가 실제로 그리는 대로 맞췄다.
- **작은 원**: `MakeBox`는 브러시 자체의 틴트를 적용하지 않는다. 이 때문에 `Disc`가 흰색으로 그려졌다(효과 램프 중심, 브랜드 점, `?` 점). 이제 채움을 틴트로 넘긴다. SVG의 둥근 선끝 길이도 반영했다.
- **글자 굵기**: Chrome(DirectWrite)의 작은 글자는 FreeType보다 굵다. 힌팅 default, light, none 세 가지를 비교했지만 차이가 거의 없었다. 13.5px 이하 모노 글자를 한 단계(400→500) 굵게 그리면 웹에 가장 가깝다. `-S2CTextWeightBoost=0`으로 끌 수 있고 기본값은 100이다. 힌팅은 `-S2CFontHinting=default|light|none`으로 바꿀 수 있고 기본값은 light다.
- **부분별**:
  - 상단바: V1.0 대문자, gap-1, ▾ group-hover, 둥근 hover, 효과 램프 hover, `?` 아이콘을 웹 SVG로 그림, 아래 테두리.
  - 하단바: 위 테두리, 시간 3칸(/는 neutral-600), "WET / 62%" 두 줄(w-16 줄바꿈), LIVE는 둥근 4px 테두리와 neutral-500, ◗ 볼륨 단계, ⏮/⏭ disabled opacity-30.
  - 큐: 번호, 손잡이, hover 시 ✕와 왼쪽 테두리.
  - 조명 데스크: 제목 파트 accent, Stick/Flash 토글, AUTO의 ` 표시, HIT의 + 키. 디렉터에 + 키(Hit)를 추가했다.
  - 베뉴 창: 목록 기준선 정렬, 층 탭과 확대 버튼 테두리 상자, 1:1 버튼, hover한 블록 이름 상자, select의 Chrome 화살표와 안쪽 4px, 블록 셀렉트의 층별 그룹 머리.
  - 노래 창: FilePicker 머리(20/14), 행, NOW/NEW 태그, 아래 버튼 줄(primary는 accent 채움).
  - `?` 팝오버: SOUND와 유형, 파라미터 칩, 키보드 단축키 표, 닫기 버튼.

### 검증

- Editor 빌드에 성공했다. 자동화 7개(SongMapVectors, Decode, Equalizer1kHz, PlaybackClock, TrueStereoImpulse, Palette, TrackMeta)는 모두 Success였다(`.ue5-local/captures/ui/automation-ui-css.log`).
- 최종 Win64 패키지는 `20261124-231146-909-15508`이고 ExitCode 0이다. 비교 이미지는 `compare-slate-dome.png`와 `compare-slate-venue.png`다.
- hover 확인(`keys-20261124-230731`): 베뉴 행의 테두리가 white/35로, 닫기와 STAY의 테두리가 white/50으로 바뀌고 글자는 흰색이 된다. 비선택 층 탭의 글자는 neutral-200이 된다.

### 남은 차이

- 글자 폭: Slate는 글자 폭을 정수 px로 반올림해 긴 대문자열이 몇 px 다르다. SONG2CONCERT는 웹 125px, UE 약 120px다.
- 3D 장면의 밝기가 달라 반투명 바 위 글자의 대비가 다르게 보인다. 예를 들어 웹은 밝은 지붕 위라 FILE/VENUE 라벨이 거의 보이지 않는다.
- `?` 팝오버에는 웹의 돔 음향 헤드라인, 설명과 공통 노트가 없다. 데이터를 `Content/NonAssets`로 내보내야 하는데 Content가 읽기 전용이라 하지 않았다. 공통 노트는 웹 오디오 엔진 설명이라 UE에 그대로 옮기면 사실과 다르다.
- 노래 창 아트 칸은 자리 표시다. 웹 기준 캡처가 없어 노래 창과 큐는 CSS 사양만으로 맞췄다.
