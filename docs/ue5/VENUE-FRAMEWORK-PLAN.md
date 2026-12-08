# UE 베뉴 프레임워크 계획

2026-11-29 · Claude Code. 브랜치는 `claude/ue5-integrate`이고, Codex(`codex/ue5-venues`)와 Antigravity(`antigravity/ue5-venues`)를 합친 위에서 작업한다. KSPO(`claude/ue5-kspo`)는 Codex의 360 보정이 끝난 뒤 합친다.

## 목표

패키지 하나에 모든 베뉴가 들어가고, 앱의 베뉴 선택창에서 고르면 그 베뉴·모드의 맵이 열린다. 좌석 선택, FOH, 걷기 복귀가 그 베뉴의 데이터로 동작한다.

## 1단계: 이번에 한다

### 방 표(베뉴 × 모드 → 맵, 데이터 키)

`S2CVenues`에 고정 표를 둔다. 데이터 파일은 `Content/NonAssets/Venues/<key>-seats.json`, `<key>-block-map.json`, `<key>.ue.json`이다.

| 웹 id | 모드 | 맵 | 키 |
| --- | --- | --- | --- |
| dome | general / 360 | TokyoDomeGeneral / TokyoDome360 | dome-general(좌석)·dome(지도) / dome-360 |
| arena | general / 360 | Arena / Arena360 | arena / arena-360 |
| stadium | general / 360 | Stadium / Stadium360 | stadium / stadium-360 |
| gymnastic-arena | general / 360 | KspoDome / KspoDome360 | kspo / kspo-360 |
| theater | general / op | Theater / TheaterOp | theater / theater-op |
| club | general | Club | club(좌석 없음, 스탠딩) |

- 맵이 패키지에 없으면 그 방은 고를 수 없다. KSPO는 병합 전까지 해당한다.
- `bAvailable`은 맵이 있는 모드가 하나라도 있는지로 정한다.

### 현재 방

- 지금 열린 맵 이름으로 현재 방을 정한다.
- `FVenueCatalog`는 현재 방의 좌석(블록·열·좌석), 기본 좌석, 눈높이, 무대 목표, FOH 눈 위치를 읽는다.
- 블록 목록의 맨 앞에는 FOH가 온다.

### 열 이름

- 시어터에는 `OP 1`, `FAMILY` 같은 문자열 열이 있다.
- 열은 정수 키(숫자 열은 그 숫자, 문자열 열은 1000 + 순번)와 표시 이름을 함께 가진다.
- 콤보에는 표시 이름을 보여 준다.

### HUD

- 베뉴 카드에서 맵이 있는 베뉴를 고를 수 있게 한다.
- GENERAL / 360(시어터는 GENERAL / OP) 토글이 실제 모드를 고른다.
- ENTER를 누르면:
  - 다른 방이면 그 맵을 연다. `OpenLevel`에 고른 좌석을 옵션으로 넘긴다.
  - 같은 방이면 지금처럼 좌석만 옮긴다.
- 블록 그룹(돔의 A/B/F… 층 묶음)은 돔에서만 쓴다. 다른 베뉴는 블록을 웹 순서대로 그냥 나열한다.
- 블록 지도(`SS2CDomeMap`)는 돔 전용으로 두고, 다른 베뉴에서는 숨긴다. 2단계에서 일반화한다.
- 재생 중인 곡은 맵을 바꿔도 이어지게 한다. 오디오는 GameInstance 서브시스템이라 레벨이 바뀌어도 남는다. 레벨 전환 뒤 재생 위치와 큐가 그대로인지 확인한다.

### 디렉터

- `MoveToFoh`: 하드코딩한 돔 눈 위치(0, 122 m) 대신 `<key>.ue.json`의 `fohEye`와 `stageTarget`을 쓴다. 서 있는 눈은 1.71 m로 바꾼다.
- 시작 좌석: URL 옵션(`?S2CSeat=block-row-num`이나 `FOH`)이 있으면 그 자리, 없으면 그 방의 기본 좌석, 그것도 없으면 FOH.
- 관객 숨기기와 걷기 좌석 찾기는 이미 카탈로그를 쓰므로 그대로 따라온다.
- FOH 모니터·팬라이트 맵은 FOH 콘솔 메시 이름으로 찾는다. 없으면 조용히 건너뛴다(지금도 그렇게 되는지 확인).

## 2단계: 다음에 한다(도구들의 C++ 요청)

- 조명 바인딩 일반화:
  - 블라인더·스트로브 발광면(`I_DG1_47/49` 하드코딩)
  - 무빙 헤드·렌즈·플레어
  - 천장·바닥 판정(`S2CShowFixtures.cpp` `RestLens.Z < 450`)
  - 각 베뉴 `venue.json`의 `fixtureMeshes`·`flashMeshes`를 맵 태그나 `<key>.ue.json`으로 넘긴다.
- 베뉴별 룸 IR과 음향(`concertRoom(id)`). 지금은 돔 IR이다.
- 베뉴별 블록 지도(`<key>-block-map.json`)
- 시어터 층별 피커
- 관객 셰이더의 림·워시
- 시어터 리그의 곡 시점 구동, 무대 세트·선반의 구간별 색
- 패키지 자동화 테스트 자료 경로(`docs/`)

## 검증

- 에디터 빌드
- 패키지 하나로:
  - Start → 각 베뉴 GENERAL/360 맵이 열린다(로그 `LoadMap`).
  - FOH 시점이 웹 FOH와 같다(캡처).
  - 좌석을 고르면 그 자리로 간다.
  - 곡이 맵 전환 뒤에도 이어진다.
- 자동화 7/7

## 진행 상황 (2026-11-29)

- 통합 브랜치 `claude/ue5-integrate`에 Codex(`codex/ue5-venues`), Antigravity(`antigravity/ue5-venues`), KSPO(`claude/ue5-kspo`, Codex 360 보정 `4b16bec7` 포함)를 합쳤다. 쿡 대상 맵은 Start 포함 12개다.
- 1단계(방 표, 방별 카탈로그, HUD 베뉴·모드 선택과 맵 이동, 시작 자리, 재생 이어가기)와 2단계 중 조명 바인딩 일부(렌즈·헤드·블라인더 발광면을 위치로 찾기, 바닥 조명 방향 판정)를 구현했다.
- 패키지 `20261129-222113-484-3644`에서 13가지 경우를 열어 확인했다.
  - 각 맵: KspoDome, KspoDome360, TokyoDomeGeneral, TokyoDome360, Arena, Arena360, Stadium, Stadium360, Theater, TheaterOp, Club
  - `Arena?S2CSeat=FOH`, `Theater?S2CSeat=1F-1000-1`(문자열 열)
  - 모두 멈추지 않고 기본 좌석이나 FOH에서 시작한다. 캡처는 `.ue5-local/captures/framework/`에 있다.
- 첫 패키지에서 FOH 시작 맵이 첫 프레임에 멈췄다. 위치로 찾은 블라인더 발광면 후보가 쇼 데이터 칸(커스텀 데이터 3개)이 없는 메시였다. 후보를 데이터 칸이 있는 메시로 한정했다.
- 자동화 7/7(에디터).

### 남은 것

- **HUD로 실제 베뉴를 바꾸는 흐름은 직접 클릭해서 확인하지 못했다.** 확인할 것: V → 베뉴 → 모드 → ENTER → 맵 이동, 곡 이어 재생. URL 옵션 쪽(좌석 전달)은 확인했다.
- 블라인더·스트로브 발광면을 아직 못 찾는 곳: 스타디움 2개 맵, 클럽, KSPO 2개 맵. 빔·플레어·실제 조명은 동작한다. 각 베뉴 쇼 스크립트가 발광면 메시에 데이터 칸을 넣지 않았거나, 한 장치에 발광면이 여러 개다.
- 2단계 나머지:
  - 베뉴별 룸 IR
  - 베뉴별 블록 지도
  - 시어터 층별 피커
  - 관객 림·워시
  - 시어터 리그 곡 구동
  - 360 빔 경계와 방향별 큐(Codex KSPO 요청)

### 분담 (2026-11-29)

- Codex: 블라인더 발광면, 베뉴별 블록 지도, 시어터 층별 피커, 360 방향별 큐, 시어터 리그 구동, 관객 림·워시, 패키지 자동화 경로. 브랜치는 `codex/ue5-stage2`(`.worktrees/ue5-stage2-codex`), 지시서는 `docs/ue5/CODEX-STAGE2.md`.
- Claude Code: 베뉴별 룸 IR·음향(오디오 경로), Codex 결과 리뷰와 병합.

### 2026-11-29 밤 (Claude Code)

- **걷기 기물 충돌**: 콘솔·앰프·스피커 같은 무대 기물(인스턴스 64개 이하)을 걷기 충돌에 넣었다. 계속 통과하는 것은 `S2C.*` 쇼 액터, 관객(`P_*`), 대량 반복물(좌석·난간)이다(`S2CWalk::PassesThrough`, 프로브도 같은 기준).
  - 돔 걷기 프로브: 보미토리 동선은 그대로다(통과 43/76, 낙차 2는 콘코스 끝).
  - FOH에서 오른쪽은 1 m 기물에 막히고, 앞쪽은 콘솔 데스크에 막힌다.
- **베뉴별 룸 IR·wet**:
  - `docs/ue5/audio/export-room-ir.mjs`로 웹 IR을 합성했다. 대상은 arena, stadium, gymnastic-arena, gymnastic-arena-360, theater, club이고, UE 디코더에 맞춰 240000프레임으로 0을 채웠다. 파일은 `NonAssets/IR/<id>.wav`다.
  - 곡을 불러올 때 현재 방의 IR을 쓴다(`FRoom::ImpulseFile`, KSPO 360만 자기 IR).
  - 방 시작 때 웹의 wet 값을 적용한다(club 46 … dome 62).
  - **확인 대기**: 패키지에서 맵별 `S2CAudio: room IR` 로그와 재생 오류가 없는지. 마지막 패키징을 돌려 둔 상태로 끝냈다.
- **남은 것(제 몫)**:
  - 맵을 바꿔도 재생 중인 곡은 이전 방 IR로 계속 나온다(새 IR은 다음 곡부터). 같은 위치에서 IR만 바꿔 다시 준비하는 동작이 필요하다.
  - 웹 베뉴별 EQ·레벨 차이 확인.

### 2단계 작업 기록

1. **블라인더·스트로브 발광면** — 스타디움 두 모드는 기존 맵에 발광면 재질과 데이터 칸이 없고, 클럽의 블라인더 4개는 정적 메시다. 런타임이 이 메시를 식별하고 재질과 RGB 데이터를 배정한다. 이미 발광면 재질을 쓰는 KSPO 등은 메시 이름을 가정하지 않고 유닛 위치와 매칭한다. 유닛당 여러 면과 뱅크별 여러 컴포넌트를 지원한다. 패키지 로그와 HIT 캡처 검증은 아래에 기록한다.

2. **베뉴별 블록 지도** — 선택한 방의 MapKey로 도형과 층을 읽는다. 돔·아레나·스타디움은 웹과 같은 층 묶음을 유지하고 KSPO·시어터는 데이터의 층을 사용한다. 지도와 콤보는 같은 좌석 카탈로그를 참조하고 판매 대상이 아닌 블록은 표시만 한다. JSON 10개의 블록·카탈로그를 대조했다. 돔 두 모드의 F11은 카탈로그에만 있어 콤보에서 고를 수 있다. 클럽은 좌석 지도가 없는 방이다.

3. **시어터 층별 피커** — GENERAL·OP의 JSON 층별 외곽선·무대·좌석을 사용한다. 층 탭과 층 콤보를 동기화하고 지도에서 좌석을 누르면 층·문자열 열·좌석 번호를 반영한다. GENERAL 1,690석, OP 1,766석의 층 데이터가 들어 있고 OP 열 키는 기존 카탈로그와 URL 형식을 유지한다.

4. **360 빔 큐·경계** — 360 맵에서는 장착 위치의 방위를 기준으로 네 방향의 큐를 계산하고, 월드 좌표로 다시 회전한다. 방향별 기구 인덱스와 길이를 적용했다. 방별 외곽선과 좌표 오프셋으로 빔 경계를 구해 KSPO의 음의 길이 방향이 도쿄 돔의 −35 m에서 잘리던 문제를 제거했다. 웹 동시각 시트 검증은 별도로 기록한다.

5. **시어터 리그** — 객석등 페이드가 태그된 스폿·점광원·사각광원을 모두 구동하도록 확장했다. OP 재조립 스크립트는 원본 광원 타입을 쓴다. 기존 맵은 스폿 프록시를 계속 사용하며, 추적등·붐·윙·백라이트의 곡별 큐와 무대·선반 색은 웹에서 전체 기구 및 역할을 다시 내보내는 작업이 남았다.

6. **관객 림·워시** — 공용 관객 셰이더와 전 베뉴에 대한 캡처 검증이 필요한 항목이다. 이번 변경에는 포함하지 않았다.

7. **패키지 자동화 자료 경로** — 패키징 마지막에 분석·디코드·팔레트 테스트 자료를 아카이브의 `Windows/docs/ue5`에 복사한다. 기존 테스트의 프로젝트 상대 경로를 유지하며 `Private/Audio`를 수정하지 않았다.

#### 검증 인계

- 최종 에디터 빌드 성공(`.ue5-local/logs/stage2-build-final.log`). 기존 에디터 자동화 7/7(`.ue5-local/logs/stage2-editor-automation.log`).
- KSPO 360 게임 모드에서 커버리지 경고 없이 블라인더 8유닛(발광면 컴포넌트 2개)과 스트로브 4유닛(1개)이 연결되고 게임 틱이 실행됐다(`.ue5-local/captures/stage2/hud/game.log`). 기존 쿡 자료에 새 실행 파일을 얹은 예비 Stadium 실행은 맵 로드를 시작했지만 120초 안에 첫 쇼 틱이나 HIT 캡처를 얻지 못했다(`.ue5-local/captures/stage2-reuse/Stadium/game.log`). 최종 아카이브에서 대상 5맵의 로그와 HIT 캡처부터 확인한다.
- 지도 JSON 10개와 시어터 두 모드 좌석 3,456개를 카탈로그와 대조했다. Windows 도구에서 이 빌드의 게임 창을 찾지 못해 HUD의 층·블록 클릭과 좌석 점의 화면 검증은 보류했다.
- 최종 Win64 빌드는 쿡 중이었다(`.ue5-local/logs/stage2-package.log`). 완료 후 패키지로 13가지 진입·자동화, KSPO 360·아레나 360의 20·42·52초 비교를 확인한다. 검증을 재개할 때 `.ue5-local/probe/stage2-pause.flag`를 지우고 `stage2-smoke.ps1 -Package <아카이브 경로>`를 실행할 수 있다.

#### 11월 30일 지도·피커 입력 검증

- 에디터 테스트 `Song2Concert.Venue.MapInput`을 더했다. 좌석 지도가 있는 10개 방의 각 층에서 실제 Slate 클릭 핸들러가 블록 또는 좌석을 전달하는지 검사한다. 시어터 OP의 `OP 1` 문자열 열, 클럽에서 지도가 숨겨지는 조건, 좌석 점과 클릭의 좌표 변환도 검사했다.
- 에디터 자동화 8/8 통과(`.ue5-local/logs/stage2-map-automation.log`). Windows 화면에서 콤보 표시와 좌석 점을 직접 클릭해 보는 검증은 별도로 남아 있다.

#### 11월 30일 Win64 패키지와 발광면

- 파일 기반 쿡으로 전환해 Win64 Development `20261130-181621-021-10444`를 만들었다. 전날의 쿡은 Zen 플러시에서 끝나지 않았고, 이번 실행은 `-SkipZenStore`로 성공했다(`.ue5-local/logs/stage2-package-resume.log`).
- 새 패키지의 블라인더/스트로브 바인딩 유닛 수는 Stadium 4/4, Stadium360 8/4, Club 4/해당 없음, KspoDome 6/4, KspoDome360 8/4다. 어느 대상 맵에서도 발광면 누락 경고가 없었다. HIT 전후 캡처에서 각 방의 조명 기구 위치가 밝아지는 것을 확인했다(`.ue5-local/captures/stage2-final/hit-comparison.jpg`).
- 11개 베뉴 맵과 좌석 옵션 두 가지에서 13/13 로드와 쇼 틱을 확인했다(`.ue5-local/captures/stage2-final/package-results.csv`).
- 패키지에서 노출되는 SongMapVectors·Palette·TrackMeta 자동화 3/3이 통과했다(`.ue5-local/captures/stage2-final/automation/game.log`). 분석·디코드·팔레트 자료가 아카이브의 `Windows/docs/ue5`에 포함됐다.
- 패키지로 KSPO 360 HUD 점검을 재시도했다. 게임과 쇼 틱은 실행됐으나 Windows 도구에서 해당 프로세스의 창을 선택할 수 없었다. HUD의 화면 표시, 실제 마우스 선택, HUD를 통한 베뉴 변경과 곡 이어 재생은 미검증이다.

#### 11월 30일 360 웹·UE 동시각 비교

- KSPO 360 FOH를 같은 WAV의 20.01·42.00·52.00초에서 비교했다(`.ue5-local/captures/stage2-final/KspoDome360/pair-full.jpg`). 52초의 UE 빔은 무대 양옆 객석으로 뻗는다. 웹은 중앙 화면 앞에서 더 촘촘히 교차하고 아래쪽 객석까지 밝힌다. 42초에는 UE 상부 빔과 헤이즈가 웹보다 두드러진다.
- Arena 360 FOH를 같은 WAV의 20.00·42.01·52.01초에서 비교했다(`.ue5-local/captures/stage2-final/Arena360/pair-full.jpg`). 52초에는 UE 빔이 측면 스탠드를 넓게 가로지르고, 웹은 무대 양옆에서 하부 객석으로 내려가는 빔이 두드러진다. 42초에는 웹의 상부 빔이 UE보다 넓고 밝다.
- 두 비교 시트의 왼쪽은 웹, 오른쪽은 UE다. 웹 화면에는 오버레이가 남아 있다. 빔 방향과 도달은 확인했으며 프리코러스 강도, 코러스 교차 패턴, 객석 워시는 화면 차이로 남아 있다.

### 2026-11-30 통합 확인 (Claude Code)

- `codex/ue5-stage2`(발광면 바인딩, 베뉴별 블록 지도, 시어터 층별 피커, 360 섹터 조준, 시어터 객석등 페이드, 패키지 자동화 자료)를 통합 브랜치에 합쳤다(`a6319c36`).
- 패키지 `20261130-181621` 다음 통합 패키지 `20261130-191042-564-31464`의 13가지 경우 확인:
  - 모두 멈추지 않고 기본 좌석이나 FOH에서 시작한다.
  - 발광면 경고 0건, IR 읽기 오류 0건이다.
  - 맵마다 자기 방의 IR을 읽는다: 돔 GENERAL·360은 tokyo-dome-general, 아레나 두 모드는 arena, 스타디움 두 모드는 stadium, KSPO는 gymnastic-arena와 gymnastic-arena-360, 시어터 두 모드는 theater, 클럽은 club.
- 걷기 프로브는 어제와 같다: 보미토리 통과 43/76, FOH에서 앞쪽은 콘솔에 막히고 오른쪽은 1 m 기물에 막힌다.

### 2026-11-30 3단계 — 관객 림·워시 및 360 빔·밝기 (Antigravity)

- **관객 림·워시(`a6f31e45`)**:
  - `ue5/scripts/update_person_material.py`와 `ue5/scripts/create_dome_crowd.py`로 `/Game/Porting/Show/MPC_S2CShow`에 `CrowdRim`, `CrowdRimColor`, `CrowdWash`, `CrowdAmb`, `CrowdStage` 파라미터를 추가하고 `/Game/Porting/Materials/M_S2C_Person`에 `PixelNormalWS` 기반 `CrowdRimWash` 이미시브 노드를 구성했다.
  - `S2CShowDirector::ApplyCrowdParameters()`가 `DriveFlashes`에서 계산한 `BlinderAvg`, `StrobeAvg`를 바탕으로 `club`, `theater`, 콘서트 룸(`KspoDome`·`TokyoDomeGeneral`·`Arena`·`Stadium` 및 360 변형)별 웹(`people.js`, `concert-production.js`, `club.js`, `theater.js`)과 동일한 림·워시·앰비언트 색을 매 프레임 MPC에 기록한다.
- **360 빔 교차·밝기 및 `MakeLook` 일치(`966e9758`)**:
  - `S2CShowDirector::HandleSongLoaded`에서 빈 아티스트 폴백을 웹(`src/App.jsx:297`)과 동일한 `"your file"`로 맞춰 `pop-structure-44k.wav`의 `MakeLook` 결과(`sticks=1, col=2, move=3, pace=1.0, hit=0`)가 웹과 같아졌다.
  - `ConfigureRoundCues`에서 `KspoDome360`·`Arena360` 상부 기구는 웹의 월드 공간 조준을 유지(`SectorCue.Reset()`), KSPO 중앙 열 `[44..50]`은 `Group = 12, BeamGain = 0.50f`로 분리하고, 4개 360 맵 공통으로 `bFloor` 기구를 섹터 회전에서 제외하고 `bDelay`를 `Lift = 1.0f, BeamGain = 0.58f`로 고정하며 `Wash` 기구의 `BeamGain = 0.0f`로 꺼서(`render.js:179` 대응) 뿌연 빔 베일을 없앴다.
  - `KspoDome360/create_show.py`에 `MI_S2C_Beam`(`BeamIntensity = 0.62`), `Show_LocalHaze_*` 감쇠(`0.025 / 0.020`), `Show_PostProcess` 노출 바이어스 `0.12`를 적용했고, `Arena360/create_show.py`에 `MI_S2C_Beam`(`BeamIntensity = 0.85`), `Flash_*` `Softness = 0.78`, `FLASH` 물리 `SpotLight` 제거, 수동 노출 바이어스 `0.22`를 적용했다.
- **검증**:
  - 에디터 빌드(`Song2ConcertEditor Win64 Development`) 성공 및 자동화 테스트 **8/8 통과**(`.ue5-local/logs/editor-automation-step2.log`).
  - Win64 Development 패키지(`20261130-204351-860-30800`) **13가지 경우 전부 크래시/정지 없이 완료**(`.ue5-local/captures/stage3-final/package-results.csv`).
  - 전체 **11개 맵**(`KspoDome`, `KspoDome360`, `TokyoDomeGeneral`, `TokyoDome360`, `Arena`, `Arena360`, `Stadium`, `Stadium360`, `Theater`, `TheaterOp`, `Club`)의 웹-대-UE 비교 시트(`.ue5-local/captures/stage3-final/<Map>/pair-full.jpg`) 생성 및 육안 확인 완료.
- **남은 차이**:
  - 웹 `src/three/show.js:282`의 프리코러스 마지막 박자 조건이 `60 / bps`(약 28초)로 되어 있어 14.3초 프리코러스 내내 웹 캡처의 무버가 꺼지지만, UE(`1 / Bps`)는 의도대로 프리코러스 무버가 켜져 있다.
  - `Arena360` 웹 캡처 스크립트가 `20s -> 42s`를 직접 점프해 `42s` 스냅샷에서 `spot` 빔이 회전 중간에 잡히는 반면, 연속 재생하는 UE는 하우스 방향으로 정렬된다.
  - `KspoDome360` 42초 프리코러스에서 `-Z` 측 빔 일부가 FOH 근처를 지나며 상단 LED 박스 주위에 약한 헤이즈가 남는다.
  - `Club` 20/42/52초에서 관객 림 윤곽은 웹과 일치하나 UE의 천장·무대 전반 워시 노출이 웹보다 밝다.

### 남은 것

- 재생 중에 맵을 바꾸면 그 곡은 이전 방 IR로 계속 나온다(새 IR은 다음 곡부터).
- 실제 게임 HUD에서 블록 지도 콤보·좌석 점 표시(Codex는 Slate 자동화로만 확인했다)
- 관객 림·워시
- 360 프리코러스 밝기와 코러스 빔 교차 패턴 차이

### 2026-11-30 시어터 3단계

- OPEN PIT는 추적등 두 개와 빔, 선반 워시 두 개, 작업대 키를 재생 상태와 곡 에너지로 구동한다. OP SEATING은 백라이트 8개, 붐 10개, 윙 4개, FOH 14개, 추적등 2개와 무대 조명 6개를 웹의 팔레트·에너지·조준 규칙으로 구동한다.
- OPEN PIT 선반의 파랑·청록·초록 변화와 OP SEATING 무대의 정면·후면 워시를 적용했다. 두 모드의 앞쪽 스트립과 렌즈는 팔레트와 기구 밝기를 따른다. 기존 시어터 맵에서 리그를 연결하며, 이후 스크립트로 맵을 재생성할 때는 빔 뱅크에 태그가 붙는다.
- UE 5.8 에디터 빌드 성공. `Automation RunTests Song2Concert` 8/8 통과(`.ue5-local/logs/stage3-automation-retry.log`).
- 기존 통합 쿡에 3단계 실행 파일을 얹은 예비 실행은 13/13 통과했다. 맵 11개에서 쇼 틱이 실행됐고 두 좌석 URL은 요청한 위치로 이동했다. 새 쿡의 결과와 구별해 `.ue5-local/captures/stage3-provisional/results-all-13.csv`에 기록했다.
- 최종 Win64 Development 패키지는 `20261130-200524-488-28008`이다. 공용 UAT 잠금이 풀린 뒤 작업 트리의 파일 기반 캐시로 쿡·패키징을 마쳤다(`.ue5-local/logs/stage3-package-retry.log`).
- 같은 패키지에서 OPEN PIT의 빔 2개와 무대 광원 5개, OP SEATING의 빔 38개와 무대 광원 6개를 연결했다. `.ue5-local/captures/stage3/{Theater,TheaterOp}/pair-full.jpg`에 20·42·52·114초의 웹·UE 비교를 남겼다. 두 렌더러의 캡처 시점 차이는 최대 0.02초다. OPEN PIT의 선반 색 변화와 OP SEATING 백라이트의 움직임을 확인했다. 선반 채도, 개별 빔의 기울기·폭, 객석 윤곽에는 차이가 남는다.
- 최종 패키지에서 맵 11개와 좌석 URL 두 가지가 **13/13** 통과했다. 아레나 FOH와 시어터 1F 행 키 1000의 1번 좌석 이동도 로그에서 확인했다. 결과는 `.ue5-local/captures/stage3/package-results.csv`에 있다.

### 2026-11-30 저녁 (Claude Code)

- **재생 중 IR 교체**: 맵을 바꾸면 같은 곡·같은 위치에서 새 방 IR로 렌더러를 다시 만든다(`UseRoomImpulse`). 맵이 정리될 때 신스를 먼저 내려놓아, 사라진 월드에 접근하던 충돌을 막았다. 확인: 돔에서 재생 12 s에 클럽으로 이동하면 12.05 s에 club IR로 바뀌고 25.9 s까지 이어진다(테스트 인자 `-S2CTravelAt=<초>:<맵>`).
- **KSPO 360 무대 앞 흰 공**: 게임 기본 플레이어 폰(공 메시)이었다. 맵의 PlayerStart가 FOH 카메라 30 m 앞에 있고, 360은 카메라가 그쪽을 본다. 모든 맵에서 폰을 숨기고 충돌을 껐다.
- **Codex 3단계 병합**: 시어터 곡 구간별 리그, 무대·선반·렌즈 색(`S2CTheaterRig.cpp`).
- **통합 패키지 확인**:
  - 13가지 경우 모두 멈추지 않고 열린다. 맵마다 자기 방 IR을 쓴다.
  - 게임 안 HUD를 실제 입력으로 확인했다(`.ue5-local/captures/ui/keys-20261130-212102/`).
    - 아레나: 블록을 누르면 강조되고 콤보가 바뀐다.
    - 시어터: 층 탭, 객석 배치도, 층·열·좌석 콤보와 기본 좌석 점이 나온다.
- 남은 것: Antigravity 3단계(관객 림·워시, 360 빔)

- 시어터 곡별 리그·무대 색(Codex 담당)
- 웹 `show.js:282`의 `60 / bps` 오타 여부 확인 및 `Club` 전반 워시 밝기 미세 조정

### 2026-11-30 밤 통합 확인 (Claude Code)

- Antigravity 3단계를 합쳤다(`dcd070ea`): 관객 림·워시(MPC + `M_S2C_Person`), KSPO 360·아레나 360 빔·밝기.
- 통합 패키지 확인:
  - 13가지 경우 모두 정상이다. 자동화 8/8.
  - FOH 모니터 3대와 팬라이트 맵이 돔·아레나·스타디움·KSPO의 GENERAL·360(8개 맵)에서 모두 붙는다.
  - 시어터·클럽에는 FOH 콘솔이 없다. 웹도 이 두 곳은 공연 제작 코드(`concert-production.js`의 `fohScreens`)를 쓰지 않으니 같다.
- 남은 것:
  - 웹과의 세부 차이: 각 REPORT, 360 무버 큐 시점, 클럽 워시 밝기
  - 다른 베뉴 걷기 프로브
  - 베뉴별 EQ·음량 비교
  - 시작 맵 선택
  - main 병합·푸시

### 2026-11-30 늦은 밤 (Claude Code) — 코드는 넣었고 빌드·확인은 내일

사용자 요청으로 넣은 것. 마지막 패키지 확인은 끝내지 못했다. 백그라운드로 돌린 묶음 확인은 `.ue5-local/captures/round/`에 결과를 남긴다.
- 앱 아이콘: 로고를 가운데로 옮겼다(그림 중심 128/256).
- 상단바 오른쪽 끝에 종료(✕) 버튼을 넣었다.
- 다음 곡 미리 준비: 재생 3초 뒤 대기열 다음 곡을 디코딩하고 재생기까지 만들어 둔다(`Preload`). 곡이 끝나면 바로 이어진다.
- 베뉴 전환 중 소리 유지: 곡을 맵에 속하지 않는 2D 사운드(`US2CSongSound`, `CreateSound2D` persistent)로 튼다. HUD 이동 때 일시정지를 없앴다.
- LIVE 토글: 웹처럼 아레나·돔·스타디움·KSPO에서만 보이고, 누르면 같은 위치에서 재생기를 다시 만든다. 새 곡이면 태그 기준으로 돌아간다.
- KSPO 밝기: 객석 조명 ×1.7, 노출 +0.6 EV(`FRoom`), 응원봉 ×1.7.
- 응원봉 깜빡임: 모든 `M_S2C_Stick`에 반응형 AA를 켜고 최소 크기를 2.2 → 3 px로 올렸다(`ue5/scripts/fix_sticks.py`, 쇼 스크립트를 다시 돌리면 이것도 다시 돌린다).
- KSPO 360 무대 앞 흰 공(기본 폰)을 숨겼다(이미 확인).
- 팬라이트 맵: 무대 윤곽선을 없앴고, 콘솔에서 무대를 보는 방향이 지도 위쪽이 되게 돌렸다(KSPO 360처럼 반대쪽 콘솔도).
- 테스트 인자 `-S2CPitch=<도>`: 시작 시 시선 각도(FOH 콘솔 확인용)

### 내일 할 일

1. 빌드·패키징 후 확인:
   - 종료 버튼
   - 아이콘
   - 다음 곡이 끊김 없이 이어지는지
   - 재생 중 베뉴 전환에서 소리가 끊기지 않는지
   - LIVE 토글
   - KSPO 밝기
   - 응원봉 깜빡임
   - 팬라이트 맵 방향·윤곽
2. FOH 콘솔 화면이 게임에서 보이는지: `-S2CPitch=-32`로 아레나·돔·KSPO FOH에서 콘솔을 내려다보는 캡처(텍스처 덤프는 정상)
3. 스타디움 GENERAL 돌출무대 다리(x ±24 m, z 46~50 m, 아랫면 2.14 m) 아래 통과: `.ue5-local/stadium-span.json` 걷기 프로브로 무엇에 막히는지 보고 고친다.
4. 맵 13가지 회귀, 자동화 8/8, 커밋·푸시

### 2026-12-01 스타디움 GENERAL 걷기 (Codex)

- 돌출무대 프레임 충돌을 웹과 맞췄다. Win64 패키지에서 다리 아래 6/6, 다리 윗면 2/2 통과와 경사로 옆면 차단을 확인했고, 에디터 자동화는 8/8 통과했다. [Stadium REPORT](venues/stadium/REPORT.md)

### 2026-12-01 패키지 확인 (Claude Code)

위 "내일 할 일" 1~3의 결과. 캡처는 `.ue5-local/captures/v1201/`, 실제 입력 캡처는 `.ue5-local/captures/ui/keys-20261201-*`에 있다.

- 다음 곡 미리 준비: 40초 곡 다음 곡을 재생 중에 준비했고, 끝나자 "was readied, starting at once"로 바로 이어졌다.
- 베뉴 전환 중 재생 유지: 돔 12초에서 클럽으로 옮기는 2.7초 로딩 동안 곡 시간이 계속 흘렀고(14.72초), 클럽 IR로 그 자리에서 바뀌었다.
- LIVE 토글: 실제 클릭으로 켜기·끄기가 모두 된다. 재생기는 같은 위치에서 다시 만들어진다. 자동 클릭 3번 가운데 1번이 앱에 닿지 않은 적이 두 번 있었는데, 원인은 찾지 못했다.
- 종료 버튼: 실제 클릭으로 `RequestExit` 후 정상 종료된다. ✕ 글자가 원 중앙에서 벗어나 있어 직접 그리는 마크(`SS2CMark::EKind::Close`)로 바꿨다.
- KSPO 밝기: 20·52초 캡처에서 객석·천장이 전보다 밝다.
- FOH 콘솔 화면이 안 보이던 원인 두 가지를 고쳤다.
  - `M_S2C_LedScreen`에 인스턴스 메시 사용 플래그가 없었다. 쿠킹한 게임은 기본 재질(체크 무늬)로 대체한다. 사용자가 본 "켜졌다가 체크 무늬 뒤 사라짐"이 이것이다.
    - `ue5/scripts/fix_material_usage.py`로 플래그를 켰다. `M_S2C_FixtureLens`의 Nanite 플래그도 함께 켰다.
  - 캔버스로 그린 뒤 렌더 타깃의 밉맵을 다시 만들지 않았다. 무대 스크린(`S2C::DrawScreen`)은 다시 만든다. 콘솔에서 보면 작은 밉을 읽는데 그 밉이 검은 채였다.
    - `S2CFohScreens`·`S2CFanMap`에서 그린 뒤 `UpdateResourceImmediate(false)`를 부른다.
  - 아레나 FOH에서 룸 분석기와 조명 큐 화면이 보이는 것을 확인했다.
- Codex 스타디움 작업(`codex/ue5-stadium-span`)을 합쳤다.

### 2026-12-08 사용자 요청 7건 (Claude Code)

실제 입력 캡처는 `.ue5-local/captures/ui/keys-20261208-*`, 비교 캡처는 `.ue5-local/captures/v1208/`에 있다.

- 큐 다음 곡에서 재생 버튼과 우상단 LOADING이 계속 돌던 문제를 고쳤다.
  - 미리 준비한 곡은 라이브러리 호출 안에서 바로 시작된다. 그래서 `OnSongLoaded`가 디렉터 Tick보다 먼저 와서, Tick이 그 뒤에 `PendingLoad`를 다시 채웠다.
  - 이제 Tick은 재생기가 이미 그 파일을 들고 있으면 대기로 두지 않는다. 미디어 키 "다음"으로 넘긴 뒤에도 일시정지 아이콘이 나오고 LOADING은 없다.
- 우상단 ✕를 원 중앙에 맞췄다.
  - 버튼이 반 픽셀 위치에 놓이면 원(박스 브러시)은 픽셀에 맞춰 그려지고 선은 그렇지 않아서, ✕가 반 픽셀 위에 있었다.
  - 마크의 중심을 원과 같은 만큼 맞춘다.
- 큐 드래그 순서 변경이 안 되던 문제를 고쳤다.
  - `STableRow`는 선택 모드가 None이면 드래그 감지도 마우스 캡처도 하지 않는다. 그래서 드래그도, 행 클릭(`JumpTo`)도 되지 않았다.
  - 큐 행(`SS2CQueueRow`)이 직접 드래그를 감지한다. 실제 드래그로 c-pop-copy가 b-noise 위로 올라갔고, 다음 곡 준비도 c로 바뀌었다.
- EXPORT FLAC 버튼(`BottomTransport.jsx`)을 넣었다.
  - 웹 `renderOffline`과 같다. 이 방의 IR, 현재 WET·LIVE, 볼륨 1, 방 꼬리 6초.
  - 48 kHz 24비트로, 엔진의 libFLAC으로 백그라운드에서 인코딩한다. 저장 위치는 `다운로드\<곡> — <베뉴 종류>.flac`이다.
  - 진행 중에는 `RENDERING… n%`가 버튼을 채운다. 곡이 없으면 라이브러리를 연다.
  - 40초 곡 → 46.0초, 2,208,000프레임을 ffmpeg로 끝까지 디코드했다(아레나·돔 둘 다).
  - 걸린 시간은 돔(긴 IR)에서 약 27초다. 실시간의 약 1.7배 속도다.
  - libFLAC은 모듈 의존이 아니라 라이브러리만 링크한다. 그 include 폴더의 `assert.h`가 dr_flac의 `assert`를 가린다.
- 플로어 팬라이트 반/4분할이 정확하지 않던 문제를 고쳤다(`ue5/scripts/fix_floor_zones.py`).
  - 웹은 플로어 블록에 "열 번호 / (열 수 − 1)"을 준다. 마지막 열이 1.0이 되어 `frac()`로 첫 절반·첫 4분면으로 넘어갔다.
  - 가운데 펜도 중심선에 걸쳐 있었다. 360 맵에서는 펜이 4분면 경계에 걸쳐 수백 개가 다른 4분면에 들어갔다.
  - 이제 플로어 스틱마다 자기 위치를 쓴다. 엔드 스테이지는 플로어 폭을 가로지르는 위치, 360은 무대 둘레 각도(웹의 aPlace.x)다.
  - 돔·스타디움에 아레나·KSPO까지 8개 맵에서, 잘못된 절반·4분면에 든 스틱이 0개다.
- 관객 테두리 조명(`CrowdRim`)을 웹의 1에서 0.25로 낮췄다.
- 미디어 키(웹 `useMediaSession.js`)를 넣었다(`App/S2CMediaControls`).
  - Windows 시스템 미디어 전송 컨트롤에 창을 등록한다. 재생·일시정지·다음·이전(곡 처음으로)·탐색이 키보드 미디어 키, 헤드셋 버튼, Windows 미디어 오버레이에서 된다.
  - 오버레이에는 곡 제목·아티스트와, 앨범 자리에 베뉴 이름이 나온다.
  - 실제 키 입력(재생/일시정지 → 다시 → 다음)이 앱에 닿아 그대로 동작했다.
- 최종 패키지(`20261208-194800`) 확인 결과
  - ✕의 무게중심이 원 중심과 같다(1867.5, 38.5).
  - 돔에서 미디어 키 일시정지·재생이 동작했다.
  - 돔에서 FLAC 내보내기가 끝까지 됐다. 진행 표시가 차오르고, 끝나면 다운로드 폴더가 열린다.
  - 13개 맵 회귀 13/13, 자동화 8/8.

### 2026-12-09 돔 플로어 4분할·스타디움 360 단변 선 (Claude Code)

- 돔 플로어의 4분면 선을 통로에 맞췄다(`ue5/scripts/fix_floor_zones.py`).
  - 지난번에는 플로어 폭을 정확히 4등분했다.
  - 돔 플로어는 무대 옆 날개 때문에 앞이 넓고 뒤가 좁다. 그래서 바깥 4분면이 날개와 펜 한 줄(플로어의 20%)뿐이었다.
  - 그 선이 옆 펜의 가장자리 80 cm도 잘랐다. 2층 뒤(E28)에서 보면, 무대 옆 쐐기 하나가 옆과 다른 색이었다(사용자 스크린숏).
  - 이제 4분면 선은 스틱이 4분의 1씩 나뉘는 선에서 6 m 안, 펜을 가장 적게 가르는 곳(통로, 펜 사이 이음)에 둔다.
    - 바깥 4분면은 플로어의 20–30%를 담아야 한다. 선은 가운데 양쪽으로 같은 거리에 둔다.
    - 그런 곳도 다 붐비면(4분의 1 이상) 고르게 나눈다.
    - 절반 선은 그대로 가운데다.
  - 맵마다 결과
    - 돔은 ±23.75 m 통로다. 비율은 28.5 / 21.5 / 21.4 / 28.6%, 잘리는 펜이 없다. 여러 열에 걸친 앞줄 블록은 통로에서 나뉘고, 가운데 펜은 중심선에서 나뉜다.
    - 아레나는 ±14.26 m 통로다.
    - 스타디움은 펜 사이 틈이 없는 한 판이고, KSPO는 펜이 고르지 않다. 둘 다 고르게(25%씩) 나눈다.
- 스타디움 360이 단변 한가운데에서 색이 끊기던 문제를 고쳤다.
  - 이 맵은 돔(엔드 스테이지)이 만든 공용 스틱 머티리얼(round 0, turn 0)을 쓰고 있었다.
    - 그래서 4분면·절반 선이 단변 한가운데에 섰다.
    - 둘레를 도는 효과도 끝(각도 1)에서 시작(0)으로 이어지지 않았다.
  - 웹처럼 원형 방, 분할을 1/8 돌린(splitTurn 0.125, 선이 네 모서리) 자기 머티리얼을 쓴다.
    - 머티리얼 위치는 `/Game/Porting/Stadium360/Materials/M_S2C_Stick`이다.
    - 만드는 스크립트는 `ue5/scripts/venues/stadium360/fix_stadium360_sticks.py`다.
  - 웹 큐 가운데 셋이 원형에서도 둘레 한 바퀴의 일부만 돌아 각도 0에서 색이 튀었다(`create_dome_show.py` `ROUND_CLOSE`).
    - 기울어진 그라디언트 둘, 상승 조수의 두 색, 브리지의 펄스다.
    - 원형에서는 한 바퀴에 정수 주기로 돌고, 펄스도 둘레를 돈다. 엔드 스테이지는 웹 그대로다.
  - 같은 좌석·같은 곡 시각으로 이전/이후를 비교했다(546구역 10열). 이전에는 프리코러스·코러스·브레이크마다 단변 한가운데에 날카로운 선이 섰고, 이후에는 없다.
- 테스트용 시작 옵션을 넣었다. 그래픽 테스트는 소리를 끄고 한다(사용자 요청).
  - `-S2CYaw=<도>`: 시작 시선을 그만큼 돌린다.
  - `-S2CVolume=<0..1>`: 출력 음량이다. 곡과 쇼는 그대로 돈다.
  - `Test-DeskKeys.ps1`은 기본으로 무음이다(`-Sound`로 켠다).
