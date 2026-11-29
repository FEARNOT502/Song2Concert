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
