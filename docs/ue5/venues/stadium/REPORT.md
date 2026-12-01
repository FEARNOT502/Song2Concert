# Stadium GENERAL (`/Game/Maps/Stadium`) UE5 이식 보고서

> 작업 브랜치: `antigravity/ue5-venues` (`.worktrees/ue5-venues-ag`)  
> 대상 맵: `/Game/Maps/Stadium` · 에셋 루트: `/Game/Porting/Stadium/**`  
> 웹 원본: `src/three/venues/stadium.js`, `src/three/stands.js`, `src/three/concert-production.js`

---

## 1. 단계별 작업 내용 및 수치 (웹 vs UE)

### A. 웹 내보내기 및 UI 데이터 (`docs/ue5/venues/`)
- 공용 웹 진입 헬퍼 작성: [web-venue-session.mjs](file:///C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-venues-ag/docs/ue5/venues/web-venue-session.mjs) (`Venue` / 모드 / 좌석 또는 `FOH` 선택 및 `.s2c-load.is-done` 대기)
- UI/좌석 데이터 내보내기 ([export-stadium-ui-data.mjs](file:///C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-venues-ag/docs/ue5/venues/stadium/export-stadium-ui-data.mjs)):
  - [stadium-seats.json](file:///C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-venues-ag/ue5/Content/NonAssets/Venues/stadium-seats.json): 판매 좌석 **62,716석**, **195개 블록**
  - [stadium-block-map.json](file:///C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-venues-ag/ue5/Content/NonAssets/Venues/stadium-block-map.json): 피커 블록 폴리곤 지도 포함
  - [stadium.ue.json](file:///C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-venues-ag/ue5/Content/NonAssets/Venues/stadium.ue.json): `map="/Game/Maps/Stadium"`, `fohEye=[0, 2.8, 126]`, `stageTarget=[0, 12.309, 20]`, `houseRef=80`, `houseDecay=1.25`
- 3D 장면·관객·스크린 내보내기 (`export-stadium-{venue,crowd,screens}.mjs`, `capture-stadium-web-show.mjs`):
  - `structure.glb` (`68,464,456 B`): **276 meshes**, `744,437 tris`
  - `instanced.glb` (`8,972,024 B`): **331 prototypes**, **102,643 instances**, `3,713,472 tris`
  - `venue.json`: **6 SpotLights**, 물리 좌석 `seatCount=92,957`, 기준 카메라 `eye=[0, 2.8, 126]`
  - `crowd/people.glb` + `crowd.json`: **75,201명** (착석 cell 4 = `60,862` + 스탠딩 cell 5 = `14,339`; 하늘 별 `700`개 분리 필터링) 및 통로등 **3,324개**
  - `crowd/fanlights.json`: **75,201개** (`round=0, turn=0`)
  - `screens/screens.json`: 메인 무대 `75 × 25 m` (`aspect=3.0000, bright=1.85, pitch=0.0050, centre=[0, 17.4, 14.3]`) + 동측 스코어보드 `23.88 × 8.15 m` (`aspect=2.9301, bright=1.3, pitch=0.0120, centre=[-0.12, 29.95, 180.3]`)

### B. UE5 에셋 임포트·재질·맵 조립 (`ue5/scripts/venues/stadium/`)
| 항목 | 웹 원본 수치 | UE5 이식 수치 | 비고 |
| --- | --- | --- | --- |
| 메시 임포트 (`import_stadium_venue.py`) | 607 (`276` Structure + `331` Instanced) | **607 / 607** (`missing=0, extra=0`) | 100% 일치 |
| 재질 변환 (`convert_stadium_materials.py`) | glTF 재질 세트 | **269개 MI** (`/Game/Porting/Stadium/Venue/Materials/`) | `lit: 444, translucent: 5, unlit: 165, custom: 4, skipped_effect: 1`; 공용 `M_S2C_*` 미수정 |
| 커스텀 하늘·아치 (`create_stadium_sky_and_arch.py`) | `nightSky` + `wembleyArch` | `M_S2C_Stadium_NightSky` (`S_Mesh_1`), `M_S2C_Stadium_Arch` (`S_Mesh_220`) | `struct S2CSky` 래핑으로 SM5/SM6 셰이더 무오류 컴파일 |
| 맵 조립 (`create_stadium_venue_map.py`) | Structure `276`, Instanced `102,643`, Seats `92,957`, SpotLights `6` | `structure_actors: 276`, `hism: 277` (`102,428` instances) + `single_actors: 53` + effect `1` skipped, `seat_instances: 92,957`, `lights: 6` | HouseSpot `decay=1.25` 를 `HOUSE_REF=80` 역제곱 보정(`~34,500 cd`) |
| 관객 (`create_stadium_crowd.py`) | `75,201`명 | **75,201명** (`skipped 0`, 16 Nanite HISMs) | 100% 일치 |
| 조명·응원봉·디렉터 (`create_stadium_show.py`) | `32` beam, `24` spot, `22` wash, `18` par, `4` blinder, `4` strobe, `75,201` fanlights, `3,324` aisle | `beam: 32, spot: 24, wash: 22, par: 18, flash_blinder: 4, flash_strobe: 4, fanlights: 75,201, aisle_lights: 3,324, lightsticks: 78,525, director: true` | 100% 일치 (`I_Mesh_225..228`, `I_SG2_51/53`) |
| 스크린 (`create_stadium_screens.py`) | `75×25 m` 메인 + `23.88×8.15 m` 스코어보드 | `S_LED_screen_2` (`75×25`) + `S_Mesh_197` (`23.88×8.15`) + `Show_ScreenLight` | 동일 |
| 시각 보정 (`fix_stadium_visuals.py`) | 무대 드레이프, LED 스트립, 데크/풋라이트 | `I_masking_1..3 -> M_S2C_StageDrape`, `S_LED_strips_1 -> M_S2C_Stadium_LedStrip` (Nanite), `I_deck_led_housing_1..4` & `I_footlight_1..5` (`Roughness >= 0.78, Metallic * 0.3`), 총 **13개 컴포넌트** 갱신 | 공용 `M_S2C_LedStrip` 의 Cook 오류 우회를 위해 Stadium 전용 `M_S2C_Stadium_LedStrip` 생성·할당 |

---

## 2. 웹·UE 나란히 캡처 경로와 맞은 점·남은 차이

- **웹·UE 나란히 비교 시트 (1600×900, 6쌍)**: `.ue5-local/captures/stadium/pair-stadium-general.jpg`
  - Web: `024.56-verse`, `028.01-verse`, `038.07-pre`, `044.64-pre`, `052.04-chorus`, `065.08-verse`
  - UE: `012.15-verse`, `028.05-verse`, `038.04-pre`, `044.61-pre`, `052.25-chorus`, `065.00-verse`
- **하우스 조명 점등 캡처**: `.ue5-local/runs/20261125-214838/printwindow.png`
- **Temporal Noise 히트맵**: `.ue5-local/runs/20261125-220328/noise-heat.png`

### 맞은 점
1. **구도 및 기하 정합**: FOH 피치 뒤쪽 카메라(`eye=[0, 2.8, 126]`), 3단 적색 관중석 보울, 트러스 지붕, 우상단 웸블리 아치 격자, 무대 백라인 및 PA 어레이 위치·비율이 정확히 일치함.
2. **메인 LED 월 & 포탈 스트립**: `75 × 25 m` 메인 스크린의 앨범 커버(`blue room sessions.`)·트랙 제목(`pop-structure-44k`)·밝기·색조, 무대 외곽 `S_LED_strips_1` 팔레트 반응이 일치함.
3. **공연 섹션별 색·응원봉 파동**: `28s verse`(좌 청·우 호박 분리), `38s pre`(화이트 워시), `44.6s pre`·`52s chorus`(트러스 블라인더 플레어), `65s verse`(마젠타·골드 웨이브) 모두 웹과 동일한 분위기로 동작함.
4. **하우스 점등 & 밤하늘**: `34,500 cd` 보정된 하우스 스팟으로 관중석/바닥/아치 디테일이 선명히 보이며, 밤하늘 별빛도 재현됨.

### 남은 차이 (주로 C++ 미연동 항목)
1. **`52s chorus` 빔 vs 블라인더 비율**: 웹은 좁고 날카로운 교차 스팟 콘이 두드러지는 반면 UE는 넓은 블라인더/헤이즈 글로우가 강조됨 (`AS2CShowDirector`가 돔 메시명 `I_Mesh_138..141` 기준이며 Stadium의 `I_Mesh_225..228` 및 `stadium.ue.json`의 `beamGain=0.46`, `hazeDensity=0.00043`을 아직 읽지 않기 때문).
2. **웸블리 아치 동적 디밍**: 웹에서는 `steelMat.emissiveIntensity = 0.06 + 0.25 * house`로 공연 중 아치가 어두워지나, UE의 `M_S2C_Stadium_Arch`는 C++ `house` 파라미터 연동 전이라 상시 일정 밝기를 유지함.
3. **근경 피치 관객 표현**: 웹은 근경 피치 관객 윤곽선을 스타일라이즈드 라인으로 그리며, UE는 실루엣 Nanite 메시 + 포인트 응원봉으로 표현됨.

---

## 3. 패키지 이름 · QHD GPU · Temporal Noise · 자동화 결과

- **Win64 패키지**: `.ue5-local/packages/20261125-213921-648-29572` (`BUILD SUCCESSFUL`, `ExitCode=0`)
  - `M_S2C_Stadium_NightSky`, `M_S2C_Stadium_Arch`, `M_S2C_Stadium_LedStrip` 모두 PCD3D_SM6/SM5 셰이더 컴파일 오류·경고 0건.
  - (참고: 수정 금지 대상인 공용 `/Game/Porting/Materials/M_S2C_LedStrip.uasset`은 기존 커밋 상태의 `LedStripHoldWidth` Pin 오류로 SM5/SM6 cook 경고가 뜸)
- **QHD (`2560×1440`, `r.ScreenPercentage=75` -> 내부 `1920×1080`) `stat unit`**:
  - **정지 프레임 (`-S2CFreezeAt=15`, `.ue5-local/runs/20261125-220328/printwindow-05.png`)**:
    - `Frame: 14.87 ms` (~67 FPS) | `Game: 2.45 ms` | `Draw: 14.82 ms` | `RHIT: 2.59 ms` | `GPU Time: 13.57 ms`
    - `Mem: 2.12 GB` | `VRam: 1.69 GB / 7.07 GB` | `RenderRes: 75.0% (1920x1080)` | `Draws: 89` | `Prims: 70.0K`
  - **라이브 재생 중 (`-S2CPlay`, `.ue5-local/runs/20261125-215904/printwindow.png`)**:
    - `GPU Time: 15.64 ms` | `Game: 18.62 ms` | `RHIT: 11.11 ms` | `Mem: 3.04 GB` | `VRam: 1.68 GB / 7.07 GB` | `Draws: 676` | `Prims: 78.5K` (`PrintWindow` 캡처 프레임 기준 `Draw 102.39 ms / Frame 102.48 ms`)
- **Temporal Noise (`temporal_noise.py`, `20261125-220328`, 12연속 정지 샷)**:
  - `frame`: mean `0.0004`, p99 `0.0056`, `>0.02`: `0.10 %`
  - `stage props (deck, equipment)`: mean `0.0025`, p99 `0.0291`, `>0.02`: `1.61 %`
  - `back wall / drapes`: mean `0.0007`, p99 `0.0044`, `>0.02`: `0.01 %`
  - `trusses above stage`: mean `0.0009`, p99 `0.0108`, `>0.02`: `0.00 %`
  - `roof`: mean `0.0004`, p99 `0.0018`, `>0.02`: `0.00 %`
  - `crowd near`: mean `0.0000`, p99 `0.0013`, `>0.02`: `0.00 %`
- **UE 자동화 테스트 (`Automation RunTests Song2Concert; Quit`, `-NullRHI`)**: **7 / 7 Success** (`EXIT CODE: 0`)
  - `Song2Concert.Analysis.SongMapVectors`, `Song2Concert.Audio.Decode`, `Song2Concert.Audio.Equalizer1kHz`, `Song2Concert.Audio.PlaybackClock`, `Song2Concert.Audio.TrueStereoImpulse`, `Song2Concert.Show.Palette`, `Song2Concert.Show.TrackMeta`

---

## 4. Claude Code에 요청할 C++/프레임워크 항목

1. **`<key>.ue.json` 로더 통합 (`US2CVenues` / `AS2CShowDirector`)**:
   - `ue5/Content/NonAssets/Venues/stadium.ue.json` 등에서 맵 경로, 카탈로그 메타, `fohEye`, `stageTarget`, `keyCandela`, `beamGain(0.46)`, `hazeDensity(0.00043)`, `roofY`를 동적으로 읽도록 일반화.
2. **Stadium 룸 엔벨로프 및 음향 IR (`concertRoom('stadium')`)**:
   - 스타디움 개방형 지붕·대공간 잔향에 맞는 룸 엔벨로프 및 Convolution Reverb IR 추가.
3. **데이터 기반 조명 헤드·플래시 바인딩 및 `house` 파라미터 디밍 (`AS2CShowDirector`)**:
   - 현재 하드코딩된 도쿄 돔 이름(`I_Mesh_138..141`, `I_DG1_47/49`) 외에 Stadium 조명(`I_Mesh_225..228`: beam/spot/wash/par) 및 플래시 면(`I_SG2_51/53`: blinder/strobe)을 태그 또는 매니페스트 기반으로 바인딩.
   - `MPC_S2CShow` 등을 통해 `M_S2C_Stadium_Arch` 같은 베뉴별 구조물 발광에 `house` 강도를 실시간 반영.
4. **공용 `/Game/Porting/Materials/M_S2C_LedStrip.uasset` 컴파일 오류 수정**:
   - 커스텀 노드 `LedStripHoldWidth`의 `WorldPos` 입력 핀(input 1) 누락으로 PCD3D_SM5/SM6 cook 시 실패하는 문제 수정 (현재 스타디움은 로컬 복사본 `M_S2C_Stadium_LedStrip`으로 우회 중).

---

## 5. 못 한 것

- C++ 수정 금지 규칙에 따라 `AS2CShowDirector`의 Stadium 헤드(`I_Mesh_225..228`) 개별 틸트·팬 애니메이션 바인딩, Stadium IR 잔향 적용, `house` 연동 아치 디밍, 베뉴 전환 UI 연동은 직접 구현하지 못하고 Claude Code 요청 항목으로 기록함.
- Stadium 360 모드(`/Game/Maps/Stadium360`)는 다음 단계에서 이어서 진행 예정.

## 6. GENERAL 돌출무대 다리 아래 걷기 (2026-12-01)

### 재현과 원인

- 보행 탐침의 UE 좌표를 맵과 대조했다. 프레임 인스턴스는 X ±2,400cm, Y 4,800cm에 놓여 있고, 탐침 6개는 Y 4,700·4,800·4,900cm에서 두 다리를 가로지른다. 원본 탐침 좌표를 그대로 사용했다.
- 수정 전 패키지 `20261130-222724-292-9660`에서는 6개 모두 바닥 높이 2cm에서 5.50m를 걸은 뒤 `I_bridge_frame_2`에 막혔다. 에디터에서 높이 173cm의 복합 Visibility 트레이스가 X 2,084cm 부근에서 `Stadium_Instanced`(`StaticMeshActor_610`)의 HISM 컴포넌트 `I_bridge_frame_2`와 같은 이름의 메시 에셋에 닿는 것을 확인했다.
- 프레임 4개 컴포넌트는 `BlockAllDynamic`으로 Visibility를 막고 있었다. 메시 설정은 `CTF_USE_DEFAULT`, 단순 볼록 충돌 1개, Nanite 폴백 `Auto`였다. 단순 트레이스의 첫 충돌은 `I_bridge_frame_1`이었고, 걷기가 사용한 복합 트레이스의 첫 충돌은 `I_bridge_frame_2`였다.

### 수정

- `Stadium.umap`에서 장식 프레임 `I_bridge_frame_1..4`의 충돌 프로필을 `NoCollision`으로 바꿨다. 웹의 `walk.js`도 이 인스턴스 메시를 걷기 충돌에서 제외한다.
- `concert-equipment.js`에 맞춰 다리마다 Visibility만 막는 난간 박스 2개를 뒀다. 박스 4개의 크기는 UE X/Y/Z 기준 7×380×90cm다. 에디터에서 높이 157·173cm의 횡단 트레이스는 통과했고, 291cm 트레이스는 난간에 닿았다.
- `ue5/scripts/venues/stadium/fix_span_collision.py`로 기존 맵에 적용했고, `create_stadium_venue_map.py`에서도 맵 저장 전에 같은 함수를 호출한다. 데크와 경사로는 웹에서처럼 각각의 구조 메시가 지탱한다. `Stadium360` 맵에는 같은 다리 프레임이 없다.

### 검증

- Win64 Development 패키지 `20261201-200448-059-30340`을 만들었다. UAT 종료 코드는 0이다.
- 패키지의 실제 게임 실행 파일에서 다리 아래 원본 탐침 6개가 모두 통과했다. 탐침 코드가 입력 길이 12m에 6m를 더 검사하므로 로그에 각각 `through after 18.00 m`로 찍혔다. 바닥 높이는 전 구간 2cm였다. NullRHI와 D3D12에서 같은 결과를 얻었다. 로그는 `.ue5-local/stadium-span-after.log`와 `.ue5-local/stadium-span-capture.log`다.
- 다리 위 종방향 탐침 2개도 각각 18m를 통과했다. 경사로를 따라 바닥 높이가 185→245→185cm로 바뀌었다. 피치에서 경사로 옆면으로 들어가는 탐침 2개는 각각 5.25m 지점에서 막혔다. 네 결과 모두 수정 전 패키지와 같았다.
- 에디터에서 `Automation RunTests Song2Concert` 8/8 통과, 종료 코드 0. 패키지에서도 게임 컨텍스트 테스트 3/3이 통과했다. 로그는 `.ue5-local/stadium-span-editor-automation.log`와 `.ue5-local/stadium-span-automation.log`다.
- 다리 아래에서 무대 방향으로 1600×900 캡처를 두 장 찍었다. UE (2140, 4788, 173)cm의 다리 내부는 `.ue5-local/stadium-span-capture/ue-002.50-verse.png`, UE (2080, 4788, 173)cm의 다리 아래 가장자리는 `.ue5-local/stadium-span-capture-stage/ue-002.51-verse.png`다. 캡처용 위치는 패키지의 좌석 JSON에 일시적으로 추가했고, 촬영 뒤 원본과 SHA-256이 일치하는지 확인했다.
- 패키징 중 기존 공용 `M_S2C_LedStrip` 셰이더 컴파일 경고가 나왔다. 에디터 시작 로그에는 기존 통합 실행과 같은 `Condition failed` 메시지 15건이 있었고, 위 Song2Concert 테스트 결과는 모두 Success였다.
