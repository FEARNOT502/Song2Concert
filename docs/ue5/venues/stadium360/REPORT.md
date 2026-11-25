# Stadium 360 (`/Game/Maps/Stadium360`) UE5 이식 보고서

> 작업 브랜치: `antigravity/ue5-venues` (`.worktrees/ue5-venues-ag`)  
> 대상 맵: `/Game/Maps/Stadium360` · 에셋 루트: `/Game/Porting/Stadium/360/**` (공용 하늘/아치/관중 메시는 Stadium 자산 재사용)  
> 웹 원본: `src/three/venues/stadium.js` (`mode='360'`), `src/three/stage-plan.js`, `src/three/concert-production.js`

---

## 1. 단계별 작업 내용 및 수치 (웹 vs UE)

### A. 웹 내보내기 및 UI 데이터 (`docs/ue5/venues/stadium/*.mjs --mode 360`)
- UI/좌석 데이터 내보내기 (`export-stadium-ui-data.mjs --mode 360`):
  - [stadium-360-seats.json](file:///C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-venues-ag/ue5/Content/NonAssets/Venues/stadium-360-seats.json): 판매 좌석 **92,957석**, **291개 블록** (360° 전 좌석 개방)
  - [stadium-360-block-map.json](file:///C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-venues-ag/ue5/Content/NonAssets/Venues/stadium-360-block-map.json): 360 중앙 무대 데크·계단·마스트 폴리곤 포함
  - [stadium-360.ue.json](file:///C:/Users/ljwoo/Downloads/Song2Concert/.worktrees/ue5-venues-ag/ue5/Content/NonAssets/Venues/stadium-360.ue.json): `map="/Game/Maps/Stadium360"`, `fohEye=[0, 2.8, 126]`, `stageTarget=[0, 14.6, 64]`
- 3D 장면·관객·스크린 내보내기 (`export-stadium-{venue,crowd,screens}.mjs --mode 360`):
  - `structure.glb` (`66,142,124 B`): **304 meshes**
  - `instanced.glb` (`5,250,736 B`): **244 prototypes**
  - `venue.json` (`5,591,445 B`): **6 SpotLights**, 물리 좌석 `seatCount=92,957`, 기준 카메라 `eye=[0, 2.8, 126]`
  - `crowd/people.glb` (`1,937,764 B`) + `crowd.json` (`5,449,707 B`): **109,768명** (착석 cell 4 = `90,238` + 스탠딩 cell 5 = `19,530`; 하늘 별 `700`개 분리 필터링) 및 통로등 **3,324개**
  - `crowd/fanlights.json` (`16,325,913 B`): **109,768개** (`round=1, turn=0.125, stage=[0, 14.6, 64]`)
  - `screens/screens.json`: 중앙 8면 옥타곤 LED 월 **8개** (`S_LED_screen_{2,3,5,6,8,9,11,12}`, 각 `24 × 9.6 m`, `aspect=2.5000, bright=1.83, pitch=0.0050`) + 동측 스코어보드 **1개** (`S_Mesh_197`, `23.88 × 8.15 m`, `aspect=2.9301, bright=1.3, pitch=0.0120`)

### B. UE5 에셋 임포트·재질·맵 조립 (`ue5/scripts/venues/stadium360/`)
| 항목 | 웹 원본 수치 | UE5 이식 수치 | 비고 |
| --- | --- | --- | --- |
| 메시 임포트 (`import_stadium360_venue.py`) | 548 (`304` Structure + `244` Instanced) | **548 / 548** (`missing=0, extra=0`) | `Structure` 676 objs, `Instanced` 305 objs |
| 재질 변환 (`convert_stadium360_materials.py`) | glTF 재질 세트 | **243개 MI** (`/Game/Porting/Stadium/360/Venue/Materials/`) | `lit: 376, translucent: 5, unlit: 164, skipped_effect: 1, custom: 11`; 공용 `M_S2C_*` 미수정 |
| 맵 조립·하늘·아치 (`create_stadium360_venue_map.py`) | Structure `304`, Instanced `244`, Seats `92,957`, SpotLights `6` | `structure_actors: 304`, `hism: 211` (`103,845` instances) + `single_actors: 32` + effect `1` skipped, `seat_instances: 92,957`, `lights: 6` | `M_S2C_Stadium_NightSky`/`Arch` 연결, `HouseSpot` 역제곱 보정(`~34,500 cd`) |
| 관객 (`create_stadium360_crowd.py`) | `109,768`명 | **109,768명** (`skipped 0`, 16 Nanite HISMs) | 공용 `Stadium/Crowd` 16메시 재사용 |
| 조명·응원봉·디렉터 (`create_stadium360_show.py`) | `76` beam, `40` spot, `16` wash, `8` blinder, `4` strobe, `109,768` fanlights, `3,324` aisle | `beam: 76, spot: 40, wash: 16, flash_blinder: 8, flash_strobe: 4, fanlights: 109,768, aisle_lights: 3,324, lightsticks: 113,092, director: true` | `I_Mesh_225..227`, `I_SR3_69`/`71`, `I_Concert_equipment_2`; `beam_gain=0.46, key_candela=16000.0, stage_z=64.0` |
| 스크린 (`create_stadium360_screens.py`) | 9면 (`8× 24×9.6 m` + `23.88×8.15 m`) | **9 / 9** (`S_LED_screen_{2,3,5,6,8,9,11,12}`, `S_Mesh_197`) + `Show_ScreenLight` | `MI_S2C_Led_*` + `S2C.Screen` + `aspect` 태그 |
| 시각 보정 (`fix_stadium360_visuals.py`) | 타워 LED 스트립, 데크/풋라이트 | `S_LED_strips_1 -> M_S2C_Stadium_LedStrip` (Nanite), `I_deck_led_housing_1..4` & `I_footlight_1..5` (`Roughness >= 0.78, Metallic * 0.3`), **10개 컴포넌트** 갱신 | 360 무대에는 `I_masking_*` 드레이프 없음 |

---

## 2. 웹·UE 나란히 캡처 경로와 맞은 점·남은 차이

- **웹·UE 나란히 비교 시트 (1600×900, 6쌍)**: `.ue5-local/captures/stadium360/pair-stadium-360.jpg`
  - Web: `024.88-verse`, `028.12-verse`, `046.38-chorus`, `048.53-chorus`, `052.81-chorus`, `065.57-verse`
  - UE: `024.91-verse`, `034.91-pre`, `046.56-chorus`, `048.50-chorus`, `052.97-chorus`, `065.67-verse`
- **하우스 조명 점등 캡처**: `.ue5-local/runs/20261125-223721/printwindow.png`
- **공연 재생 캡처 (`beam_gain=0.46, key_candela=16000, stage_z=64`)**: `.ue5-local/runs/20261125-231133/printwindow.png`
- **Temporal Noise 히트맵**: `.ue5-local/runs/20261125-231500/noise-heat.png`

### 맞은 점
1. **360 중앙 무대 및 8면 옥타곤 스크린**: 4개 철제 타워·상부 링 트러스·8면 `24×9.6 m` LED 스크린(`blue room sessions.` + `pop-structure-44k`), 타워 수직 LED 스트립(`S_LED_strips_1`), 원형 무대 백라인과 PA 어레이, 우상단 웸블리 아치 격자의 구도·비율·밝기가 정확히 일치함.
2. **109,768석·스탠딩 전방위 응원봉**: `90,238` 착석 + `19,530` 스탠딩 관객 전원이 하우스 점등 및 공연 중 섹션별 색상(보라/골드 분할, 코러스 화이트/실버 워시, 벌스 퍼플/오렌지 웨이브)으로 정상 반응함.
3. **중앙 과노출 원인 해결**: 초기 `key_candela=2000000` 및 `stage_z=6400`(cm 오입력) + 무대 중첩 `LocalFogVolume`으로 발생했던 중앙 화이트아웃을 `key_candela=16000.0`, `beam_gain=0.46`, `stage_z=64.0`, `LocalHaze` 외곽 배치로 완전히 제거해 중앙 무대와 건너편 관중석이 선명히 보임.

### 남은 차이 (C++ 연동 필요 항목)
1. **`360` 플래시 면(`I_SR3_69`/`I_SR3_71`/`I_Concert_equipment_2`) 미바인딩**: C++ `AS2CShowDirector`가 돔 이름(`I_DG1_47/49`) 기준이라 360 타워/링 플래시 물리 면 발광은 정적이며 `Show_Flash` 콘/플레어/SpotLight만 동작함.
2. **`round=1, turn=0.125` 360° 응원봉 파동 및 웸블리 아치 `house` 디밍**: C++ `AS2CShowDirector`가 `<key>.ue.json` 및 `fanlights.json`의 `round/turn`·`beamGain`·아치 발광 `house` 연동 파라미터를 아직 읽지 않음.

---

## 3. 패키지 이름 · QHD GPU · Temporal Noise · 자동화 결과

- **Win64 패키지**: `.ue5-local/packages/20261125-230303-405-34956` (`BUILD SUCCESSFUL`, `ExitCode=0`)
  - Stadium / Stadium 360 모든 에셋·머티리얼 PCD3D_SM6/SM5 셰이더 컴파일 오류·경고 0건.
- **QHD (`2560×1440`, `r.ScreenPercentage=75` -> 내부 `1920×1080`) `stat unit`**:
  - **정지 프레임 (`-S2CFreezeAt=15`, `.ue5-local/runs/20261125-231500/printwindow-05.png`)**:
    - `Frame: 16.26 ms` (~61.5 FPS) | `Game: 1.78 ms` | `Draw: 16.26 ms` | `RHIT: 1.88 ms` | `GPU Time: 14.50 ms`
    - `Mem: 1.56 GB` | `VRam: 1.95 GB / 7.07 GB` | `RenderRes: 75.0% (1920x1080)` | `Draws: 81` | `Prims: 62.1K`
  - **라이브 재생 중 (`-S2CPlay`, `.ue5-local/runs/20261125-231855/printwindow.png`)**:
    - `GPU Time: 17.31 ms` | `RHIT: 18.44 ms` | `Mem: 3.42 GB` | `VRam: 2.00 GB / 7.07 GB` | `Draws: 420` | `Prims: 66.5K` (`PrintWindow` 캡처 프레임 기준 `Frame 190.60 ms / Game 146.71 ms / Draw 84.26 ms`)
- **Temporal Noise (`temporal_noise.py`, `20261125-231500`, 12연속 정지 샷)**:
  - `frame`: mean `0.0019`, p99 `0.0168`, `>0.02`: `0.69 %`
  - `stage props (deck, equipment)`: mean `0.0019`, p99 `0.0108`, `>0.02`: `0.16 %`
  - `back wall / drapes`: mean `0.0022`, p99 `0.0276`, `>0.02`: `1.60 %`
  - `trusses above stage`: mean `0.0014`, p99 `0.0182`, `>0.02`: `0.90 %`
  - `roof`: mean `0.0008`, p99 `0.0095`, `>0.02`: `0.27 %`
  - `crowd near`: mean `0.0022`, p99 `0.0145`, `>0.02`: `0.43 %`
- **UE 자동화 테스트 (`Automation RunTests Song2Concert; Quit`, `-NullRHI`)**: **7 / 7 Success** (`EXIT CODE: 0`)
  - `Song2Concert.Analysis.SongMapVectors`, `Song2Concert.Audio.Decode`, `Song2Concert.Audio.Equalizer1kHz`, `Song2Concert.Audio.PlaybackClock`, `Song2Concert.Audio.TrueStereoImpulse`, `Song2Concert.Show.Palette`, `Song2Concert.Show.TrackMeta`

---

## 4. Claude Code에 요청할 C++/프레임워크 항목

*(Stadium GENERAL 요청 4건에 추가/연계)*
1. **360 모드 `<key>.ue.json` · `fanlights` 파라미터 로드**: `stadium-360.ue.json` (`fohEye`, `stageTarget=[0, 14.6, 64]`, `map="/Game/Maps/Stadium360"`) 및 360 응원봉 파동(`round=1, turn=0.125`) 지원.
2. **Stadium 360 조명·플래시 바인딩 확대**: `I_Mesh_225..227` 무빙 헤드 틸트/팬 + `I_SR3_69`(blinder8), `I_SR3_71`(strobe), `I_Concert_equipment_2`(blinder4) 플래시 면 바인딩.
3. **Stadium GENERAL 보고서와 동일**: `concertRoom('stadium')` / Stadium IR 잔향, `house` 연동 아치 디밍, 공용 `/Game/Porting/Materials/M_S2C_LedStrip.uasset` SM6 컴파일 오류 수정.

---

## 5. 못 한 것

- C++ 수정 금지 규칙에 따라 360 조명 헤드/플래시 물리 면 바인딩(`I_Mesh_225..227`, `I_SR3_69/71`, `I_Concert_equipment_2`), `round=1 / turn=0.125` 응원봉 셰이더/디렉터 파라미터 반영, Stadium IR, UI 베뉴/모드 피커 연동은 Claude Code 요청 항목으로 남김.
