# Club (`/Game/Maps/Club`) UE5 이식 보고서

> 작업 브랜치: `antigravity/ue5-venues` (`.worktrees/ue5-venues-ag`)  
> 대상 맵: `/Game/Maps/Club` · 에셋 루트: `/Game/Porting/Club/**`  
> 웹 원본: `src/three/venues/club.js`, `src/three/venues/club-props.js`, `src/three/people.js` (`crowd3D`)

---

## 1. 단계별 작업 내용 및 수치 (웹 vs UE)

### A. 웹 내보내기 및 UI 데이터 (`docs/ue5/venues/club/*.mjs`)
- 메타데이터 내보내기 ([export-club-ui-data.mjs](file:///C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-venues-ag/docs/ue5/venues/club/export-club-ui-data.mjs)):
  - [club.ue.json](file:///C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-venues-ag/ue5/Content/NonAssets/Venues/club.ue.json): `map="/Game/Maps/Club"`, `fohEye=[0, 1.7, 6.3]`, `stageTarget=[0, 2.05, 0.4]`, `defaultSeat=null` (스탠딩 라이브하우스, 판매 좌석 JSON 및 블록 피커 없음), `fov=62, near=0.05, far=60`, `hazeDensity=0.0022`, `beamGain=0.45`.
- 3D 장면·관객·스크린 내보내기 (`export-club-{venue,crowd,screens}.mjs`, `capture-club-web-show.mjs`):
  - `structure.glb` (`563,056 B`): **11 meshes** (`S_Mesh_1..6` 실내 면, `S_Mesh_7` `7.8×2.5 m` LED 스크린, `S_Mesh_8..11` 블라인더 4구 원판), `86 tris`.
  - `instanced.glb` (`11,090,500 B`): **264 prototypes**, **662 instances**, `682,817 tris`.
    - meshopt 양자화(`club-props.glb`)의 `[0..65535]` 정수 버퍼 스케일(`~0.0001`) 반올림 오차로 단일 액터 프롭이 공중에 뜨던 문제를 `export-club-venue.mjs`에서 `maxDim > 100` 시 `Float32BufferAttribute` 변환 + `[-0.5..0.5]` 정규화 및 역행렬 보정으로 해결.
  - `venue.json` (`211,775 B`): **8 lights** (`L0..L3` 무대 SpotLight 4개 + `L4` 블라인더 PointLight + `L5..L7` 하우스 PointLight 3개), `seatCount=0`, 기준 카메라 `eye=[0, 1.7, 6.3]`.
  - `crowd/people.glb` (`1,937,764 B`) + `crowd/crowd.json`: **`crowd3D` 스탠딩 관객 303명** (`oneup 92`, `bothup 132`, `down 79`), 통로등 `0`개, 응원봉 `0`개.
  - `screens/screens.json`: **1면** (`7.8 × 2.5 m`, `aspect=3.1200, bright=1.35, pitch=0.0026, centre=[0, 2.1, 0.28]`).

### B. UE5 에셋 임포트·재질·맵 조립 (`ue5/scripts/venues/club/`)
| 항목 | 웹 원본 수치 | UE5 이식 수치 | 비고 |
| --- | --- | --- | --- |
| 메시 임포트 (`import_club_venue.py`) | 275 (`11` Structure + `264` Instanced) | **275 / 275** (`missing=0, extra=0`) | 100% 일치 (`Texture2D` 11, `MIC` 107) |
| 재질 변환 (`convert_club_materials.py`) | glTF 재질 세트 | **92개 MI** (`/Game/Porting/Club/Materials/`) | `lit: 266, translucent: 0, unlit: 7, skipped_effect: 1, custom: 1`; 공용 `M_S2C_*` 미수정 |
| 맵 조립 (`create_club_venue_map.py`) | Structure `11`, Instanced `662` (`23` contact shadow 제외 `639`), Lights | `structure_actors: 11`, `hism: 126` (`502` instances) + `single_actors: 137` + effect `1` skipped, `lights: 5` (`HouseSpot_0..3` + `Bar_PointLight`), `Club_FOH_Camera`, `PlayerStart` | 모든 무대 장비·트러스·블라인더 하우징(`blinder2`)·기타/베이스 위치 오차 0 |
| 관객 (`create_club_crowd.py`) | `303`명 (`crowd3D`) | **303명** (`12`개 `P_h*` Nanite HISMs, `cast_shadow=True`) | 100% 일치 (`oneup 92, bothup 132, down 79`) |
| 공연 리그 (`create_club_show.py`) | `5` beam, `4` wash (`28` lens), `4` par, `4` blinder | `beam: 5, wash: 4, par: 4, flash_blinder: 4` (`S_Mesh_8..11`), `Show_Key_0..3`, `Show_Haze`, `Show_LocalHaze_0`, `Show_PostProcess`, `ShowDirector` | `beam_gain=0.85, key_candela=60.0, mover_candela=80.0, stage_z=1.5`, 블라인더 `30 cd, flare 28 cm` |
| 스크린 (`create_club_screens.py`) | 1면 (`7.8×2.5 m`) | **1 / 1** (`S_Mesh_7` -> `MI_S2C_Led_S_Mesh_7`) + `Show_ScreenLight` | `S2C.Screen`, `aspect=3.1200` |

---

## 2. 웹·UE 나란히 캡처 경로와 맞은 점·남은 차이

- **웹·UE 나란히 비교 시트 (1600×900, 6쌍)**: `.ue5-local/captures/club/pair-club.jpg`
  - Web: `web-012.02-verse`, `web-028.00-verse`, `web-038.00-pre`, `web-044.60-pre`, `web-052.00-chorus`, `web-065.00-verse`
  - UE: `ue-012.03-verse`, `ue-028.04-verse`, `ue-038.00-pre`, `ue-044.60-pre`, `ue-052.01-chorus`, `ue-065.04-verse`
- **하우스 조명 점등 캡처 (`1600×900`, `-Seconds 65`)**: `.ue5-local/runs/20261126-004737/printwindow.png`
- **공연 재생 캡처 (`1600×900`, `00:48`)**: `.ue5-local/runs/20261126-004855/printwindow.png`
- **Temporal Noise 히트맵 (`2560×1440`)**: `.ue5-local/runs/20261126-005206/noise-heat.png`

### 맞은 점
1. **실내 기하·장비 및 `crowd3D` 스탠딩 실루엣**: 트러스(`club-truss`), 2구 블라인더(`blinder2`), 드럼 키트·라이저, 기타·베이스 스탠드, 웨지 모니터, 앰프 스택 배치와 FOH 시점(`eye=[0, 1.7, 6.3]`), 스탠딩 303명 실루엣 + 팔 동작 비율·림 라이트가 웹과 정확히 일치함.
2. **와이드 LED 월 (`3.12:1`)**: 정지 시 왼쪽 정사각 로고(`SONG2CONCERT`), 재생 시 `blue room sessions.` 앨범 커버와 우측 `NOW PLAYING pop-structure-44k` 및 블러 배경 레이아웃이 웹과 일치함.
3. **`44.60 pre` 블라인더 트랜지언트**: 초기 `60 cd / volumetric 0.25` 과노출을 `30 cd / volumetric 0.08 / flare 28 cm`로 보정해 블라인더 플레어와 LED 스크린 가독성을 동시에 확보함.

### 남은 차이 (C++ 수정 금지로 인한 미연동 항목)
1. **낮은 천장 조명 방향(`bFloor` 판정)**: `S2CShowFixtures.cpp:61`의 `S.bFloor = !bStand && P.RestLens.Z < 450;` 로직으로 인해 클럽 천장(`Z ≈ 277~294 cm < 450 cm`)에 매달린 `beam`/`wash`/`par` 조명들이 바닥 업라이트로 오판되어 천장 쪽으로 향하거나 빔 가시성이 낮아짐.
2. **블라인더 램프 면·무빙 헤드 메쉬 미바인딩**: `S2CShowDirector.cpp:557` 및 `S2CShowFixtures.cpp`가 도쿄 돔 메시명(`I_DG1_47`, `I_Mesh_138..141`)을 하드코딩해 클럽 로그에 `blinders: 4 units, face missing`이 기록되며, 물리 조명 헤드 회전·렌즈 플레어가 `Show_Beams`에 연결되지 않음.

---

## 3. 패키지 이름 · QHD GPU · Temporal Noise · 자동화 결과

- **Win64 패키지**: `.ue5-local/packages/20261126-003029-334-30468` (`BUILD SUCCESSFUL`, `ExitCode=0`)
  - Club 전용 에셋 및 머티리얼 PCD3D_SM6/SM5 셰이더 컴파일 오류 0건 (`DefaultGame.ini`에 `+MapsToCook=(FilePath="/Game/Maps/Club")` 추가).
- **QHD (`2560×1440`, `r.ScreenPercentage=75` -> 내부 `1920×1080`) `stat unit`**:
  - **정지 프레임 (`-S2CFreezeAt=15`, `.ue5-local/runs/20261126-005206/printwindow-05.png`)**:
    - `GPU Time: 9.97 ms` | `RHIT: 7.15 ms` | `Game: 17.84 ms` | `Draw: 47.77 ms` | `Frame: 60.49 ms` (PrintWindow 캡처 시점) | `Mem: 1.36 GB` | `VRam: 1.63 GB / 7.07 GB` | `RenderRes: 75.0% (1920x1080)`
  - **라이브 재생 중 (`-S2CPlay`, `.ue5-local/runs/20261126-005434/printwindow.png`)**:
    - `Frame: 17.62 ms` (~56.8 FPS) | `Game: 4.36 ms` | `Draw: 17.69 ms` | `RHIT: 3.70 ms` | `GPU Time: 10.29 ms` | `Mem: 1.33 GB` | `VRam: 1.67 GB / 7.07 GB` | `RenderRes: 75.0% (1920x1080)`
- **Temporal Noise (`temporal_noise.py`, `20261126-005206`, 12연속 정지 샷)**:
  - `frame`: mean `0.0005`, p99 `0.0054`, `>0.02`: `0.07 %`
  - `stage props (deck, equipment)`: mean `0.0009`, p99 `0.0080`, `>0.02`: `0.06 %`
  - `back wall / drapes`: mean `0.0007`, p99 `0.0044`, `>0.02`: `0.03 %`
  - `trusses above stage`: mean `0.0016`, p99 `0.0184`, `>0.02`: `0.80 %`
  - `roof`: mean `0.0004`, p99 `0.0033`, `>0.02`: `0.04 %`
  - `crowd near`: mean `0.0004`, p99 `0.0052`, `>0.02`: `0.03 %`
- **UE 자동화 테스트 (`Automation RunTests Song2Concert; Quit`, `-NullRHI`)**: **7 / 7 Success** (`EXIT CODE: 0`)
  - `Song2Concert.Analysis.SongMapVectors`, `Song2Concert.Audio.Decode`, `Song2Concert.Audio.Equalizer1kHz`, `Song2Concert.Audio.PlaybackClock`, `Song2Concert.Audio.TrueStereoImpulse`, `Song2Concert.Show.Palette`, `Song2Concert.Show.TrackMeta`

---

## 4. Claude Code에 요청할 C++/프레임워크 항목

1. **천장 조명 `bFloor` 판정 기준 개선 (`S2CShowFixtures.cpp:61`)**:
   - `P.RestLens.Z < 450` 절대 높이 기준 대신 베뉴 메타(`club.ue.json`의 `stageZ`) 또는 마운트 법선/홈 에임 방향으로 바닥 vs 천장 마운트를 판정(클럽 천장 조명 `Z ≈ 2.8 m`가 업라이트로 오판되는 현상 해소).
2. **소형 공연장 블라인더·조명 헤드·플래어 바인딩 일반화 (`S2CShowDirector.cpp:557`, `S2CShowFixtures.cpp`)**:
   - 도쿄 돔 메시명(`I_DG1_47/49`, `I_Mesh_138..141`) 하드코딩 대신 태그/매니페스트 기반으로 클럽 `blinders`(`face` 글로우) 및 `I_Mesh_12..14` 헤드/렌즈 플레어 바인딩.
3. **Club 룸 음향 IR (`concertRoom('club')`) 및 `club.ue.json` 로더 연결**.

---

## 5. 못 한 것

- C++ 수정 금지 규칙에 따라 `S2CShowFixtures.cpp`의 `P.RestLens.Z < 450` 천장 조명 오판 수정, 클럽 블라인더 페이스(`S_Mesh_8..11`) 발광·무빙 헤드 회전·워시/파 렌즈 플레어 바인딩, Club IR 잔향, UI 베뉴 전환 연동은 Claude Code 요청 항목으로 남김.
- 사용자 요청(`클럽까지만 마무리해줘. 콘서트홀은 클로드한테 시킬거임`)에 따라 `콘서트홀`은 손대지 않고 미선점 상태로 유지함.
