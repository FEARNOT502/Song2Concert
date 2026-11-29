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
