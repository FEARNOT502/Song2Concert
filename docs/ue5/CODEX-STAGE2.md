# Codex 작업: UE 베뉴 프레임워크 2단계

2026-11-29 · Claude Code가 작성했다. 처음부터 끝까지 읽고 진행한다. 보고와 문서는 한국어로 쓴다.

## 작업 위치

- 작업 트리: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-stage2-codex`
- 브랜치: `codex/ue5-stage2`. 통합 브랜치 `claude/ue5-integrate`(`94534fd7`)에서 갈라졌고, 모든 베뉴 맵이 이미 들어 있다.
- 이 작업 트리에서만 작업하고, 커밋도 이 브랜치에만 한다. push, main 병합, `git stash`는 하지 않는다.
- 이번 작업은 C++(`ue5/Source/**`) 수정이 허용된다. 아래 "건드리지 말 것"만 지킨다.

## 먼저 읽을 것

- `docs/ue5/VENUE-FRAMEWORK-PLAN.md`: 1단계 설계(방 표, 방별 카탈로그, HUD 이동)와 "남은 것"
- `docs/ue5/VENUE-PORT-HANDOFF.md`: 진행 표의 "Claude Code에 요청" 칸. 각 베뉴 도구가 남긴 C++ 요청이 있다.
- 베뉴 보고서: `docs/ue5/venues/*/REPORT.md`(Arena, Arena360, Theater, TheaterOp, KspoDome, stadium, club …)
- 코드:
  - `ue5/Source/Song2Concert/Public/App/S2CVenues.h`, `Private/App/S2CVenues.cpp`: 방 표와 카탈로그
  - `Private/App/SS2CHud.cpp`: `VenuePanel`, `SyncSeatSelection`
  - `Private/App/S2CUiWidgets.h/.cpp`: `SS2CDomeMap`
  - `Private/Show/S2CShowDirector.cpp`: `FindRig`, 블라인더
  - `Private/Show/S2CShowFixtures.cpp`: `FindFixtureBank`, `BindFixtureParts`

## 할 일 (위에서부터 우선)

### 1. 블라인더·스트로브 발광면 바인딩

- 패키지 로그에 `ShowDirector: blinder/strobe faces not found among the venue's meshes`가 나오는 맵: Stadium, Stadium360, Club, KspoDome, KspoDome360.
- `FindRig`에서 발광면 후보는 "쇼 데이터 칸(`NumCustomDataFloats >= 3`)이 있고, 유닛 위치 150 cm 안에, 유닛 수만큼 인스턴스가 있는 메시"다.
- 이 맵들에서 왜 못 찾는지 가려서 고친다. 가능한 원인:
  - 그 베뉴 쇼 스크립트가 발광면에 데이터 칸이나 `M_S2C_FlashFace`를 안 넣었다(`ue5/scripts/venues/<베뉴>/create_show.py`). 그렇다면 스크립트를 고쳐 맵을 다시 만든다.
  - 한 유닛에 발광면이 여러 개다. 그렇다면 C++에서 유닛당 면 수(stride)를 받아들인다.
- 확인 방법: 각 맵 패키지 로그에 경고가 없어야 한다. `=` 키(HIT) 순간 캡처에서 램프 면이 빛나는지도 본다.

### 2. 베뉴별 블록 지도

- 지금 HUD 지도(`SS2CDomeMap`)는 돔 GENERAL 전용이고, 다른 방에서는 숨긴다.
- 각 방의 `<MapKey>-block-map.json`(블록 외곽선 `blocks[{n,lv,c,p}]`, `outer`, `field`, `dz`, 무대 `decks/steps/masts`)을 읽어 그리게 일반화한다.
- 층 버튼(1F/BALCONY/2F)은 그 방의 레벨(`lv`) 목록에서 만든다.
- 웹 대응: `src/components/*BlockMap.jsx`(`DomeBlockMap.jsx`, `GymnasticBlockMap.jsx`, 아레나·스타디움·시어터 지도)
- 확인 방법: 각 방에서 지도에 블록이 보이고, 블록을 누르면 좌석 콤보가 그 블록으로 바뀌고, 고른 좌석에 점이 찍힌다.

### 3. 시어터 층별 피커

- 시어터는 블록이 `1F`/`2F`/`3F`이고 열에 `OP 1~3`, `FAMILY` 같은 문자열 이름이 있다. 카탈로그는 이미 받는다(`RowLabel`).
- 웹 피커(`src/components/Modals.jsx` 시어터 분기, "Theater uses floor/row/seat")처럼 층 → 열 → 좌석으로 보이게 하고, 시어터 지도(층별 SVG, `theater-block-map.json`)와 맞춘다.

### 4. 360 빔 방향별 큐와 빔 경계

- KSPO 360 보고서(`docs/ue5/venues/KspoDome/REPORT.md`)의 "Claude Code에 요청"과 아레나 360·돔 360·스타디움 360 요청이 대상이다.
- 360 무대는 리그가 사방을 향한다. 웹 큐(`src/three/concert-production.js`, `src/three/venues/gymnastic-show.js`의 `round` 분기, `SHOW_AXES`)처럼 방향별로 다르게 움직이고, 객석을 가로지르는 빔이 나오게 한다.
- 지금 UE는 같은 시점 웹보다 빔이 덜 퍼진다.
- 확인 방법: KSPO 360·아레나 360 웹·UE 같은 곡 시점 비교 시트(20/42/52초). `ue5/scripts/pair_sheet.py`와 각 베뉴 `capture-web-show.mjs`를 쓴다.

### 5. 시어터 리그 곡 구동과 무대 세트·선반 색

`docs/ue5/venues/Theater/REPORT.md`·`TheaterOp/REPORT.md`의 "Claude Code에 요청" 1~4가 대상이다.
- 뮤지컬 추적등과 콘서트 백라이트·측면 붐·윙·FOH 조명을 곡 구간에 맞춰 구동한다.
- 무대 세트·선반의 구간별 색을 웹처럼 바꾼다.
- 객석등 페이드에서 점광원·사각광원도 직접 구동한다.

### 6. 관객 셰이더 림·워시

- 웹 관객의 `cu.uRimColor`, `cu.uWash`(조명 색이 관객 윤곽에 비치는 것)를 `M_S2C_Person`에 더한다.
- 디렉터가 MPC로 구동한다.
- 공용 재질을 고치는 것이므로, 바꾼 뒤 모든 맵 관객이 정상인지 캡처로 확인한다.

### 7. 패키지 자동화 테스트 자료 경로

- 패키지 exe로 자동화를 돌리면 `docs/` 자료를 못 찾아 2개가 실패한다.
- 테스트 자료를 `NonAssets`로 옮기거나, 경로를 프로젝트 기준으로 찾게 한다.

## 건드리지 말 것

- 오디오 신호 처리 코드: `Private/Audio/**`의 DSP·리버브·디코드·재생 경로. 베뉴별 룸 IR과 음향은 Claude Code가 따로 맡는다.
- 걷기(`S2CWalk`)와 FOH 모니터는 고칠 이유가 없으면 그대로 둔다.
- 다른 작업 트리는 읽기만 한다.

## 실행 방법

- 에디터 빌드:
  ```
  Build.bat Song2ConcertEditor Win64 Development -Project=<worktree>\ue5\Song2Concert.uproject -WaitMutex
  ```
  엔진은 `C:\Program Files\Epic Games\UE_5.8`이다. 새 작업 트리라 첫 빌드는 10분쯤 걸린다.
- 패키징: `ue5/scripts/Package-Win64.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.8'`. 다른 작업 트리도 빌드하므로 UAT 뮤텍스를 기다리고, 충돌하면 다시 시도한다.
- 맵 확인:
  - 패키지의 **실제 게임 exe**(`Windows\Song2Concert\Binaries\Win64\Song2Concert.exe`, 첫 인자 `Song2Concert`)로 띄운다. 바깥의 부트스트랩 `Song2Concert.exe`는 바로 끝나 버려서 창을 닫을 수 없다.
  - 띄울 때 인자:
    ```
    /Game/Maps/<Map> -abslog=<맵별 로그> -windowed -ForceRes -S2CNoHud -S2CPlay=<WAV> -S2CShotAt=<초> -S2CShotDir=<폴더>
    ```
  - 내가 띄운 프로세스만 PID로 닫는다.
  - 테스트 WAV: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\.ue5-local\test-audio\pop-structure-44k.wav`
- 베뉴 스크립트로 맵을 다시 만들 때 `assemble_map`은 맵을 비우고 다시 만든다. 그 뒤 단계(crowd, show, screens)도 함께 다시 돌린다.
- 자동화: 에디터 커맨드렛 `-ExecCmds="Automation RunTests Song2Concert; Quit"`, 7/7

## 완료 기준과 보고

- 항목마다 무엇을 고쳤는지, 확인한 캡처·로그 경로, 남은 차이를 `docs/ue5/VENUE-FRAMEWORK-PLAN.md`의 "진행 상황" 아래에 적는다.
- 1·2번은 꼭 끝낸다. 3~7번은 순서대로 가능한 만큼 하고, 못 한 것은 이유와 함께 적는다.
- 최종 패키지 하나에서 모든 맵이 멈추지 않고 열리는지 다시 확인한다. 13가지 경우: 맵 11개 + `Arena?S2CSeat=FOH` + `Theater?S2CSeat=1F-1000-1`.
- 커밋은 항목마다 나눠서 `codex/ue5-stage2`에 한다.
