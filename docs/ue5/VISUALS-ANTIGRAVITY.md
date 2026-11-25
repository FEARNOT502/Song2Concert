# Tokyo Dome GENERAL 시각 품질 4종 개선 보고 (Antigravity)

- **작업 폴더**: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-visuals` (브랜치 `antigravity/ue5-visuals`, 기준 SHA `a7cb609`)
- **대상**: UE 5.8.4 `ue5/Song2Concert.uproject` 도쿄 돔 `GENERAL` 장면 (기준 좌석 `A25` 6열 4번)
- **테스트 곡**: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\.ue5-local\test-audio\pop-structure-44k.wav` (프리 30.65–44.93 s, 코러스 진입 44.93 s)
- **웹 기준 캡처**: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\.ue5-local\captures\show-review\web`

---

## 1. 항목별 원인, 수정 내용 및 전/후 비교

### 항목 4) 돌출무대(런웨이) 조명 범위 축소

- **원인**:
  - `ue5/scripts/create_dome_show.py`의 런웨이용 키 라이트 `Show_Key_2`, `Show_Key_3`(위치 `ue(±24, 23.5, 106)`, 웹 `(±24, 23.5, 106)` m)이 `half_deg = 18.0°`, `inner = 0.6` (`inner_cone_angle = 10.8°`), `attenuation_radius = 7200 cm`로 설정되어 `z = 89.6 m`를 조준했다.
  - 반면 웹 원본 `src/three/concert-production.js:646-653`은 `angle = 0.34 rad` (`19.48°`), `penumbra = 0.8` (코어 `inner = 0.20`), `decay = 2` (물리 역제곱 감쇠)로 끝 무대 앞(`frontTarget = (0, 2.2, 89.6)`)을 비춘다. UE5 스포트라이트는 `inner = 0.6`으로 중심 코어가 웹보다 3배 넓고(`10.8°` vs `3.9°`), `72 m` 감쇠 반경과 `18°` 외곽 반각 때문에 약 `38 m` 투사 거리에서 바닥 반경이 `~12.3 m` 이상 퍼져 런웨이 폭(`±2.6 m` / 끝무대 `±6.0 m`, 객석 경계 `|x| >= 9 m`, `z >= 95.2 m`) 밖의 플로어 관객까지 직접 비추고 있었다.
- **바꾼 파일 및 값**:
  - `ue5/scripts/create_dome_show.py` (`Show_Key_2`, `Show_Key_3`, 및 메인 무대 `Show_Key_0`, `Show_Key_1`의 `inner`):
    - 조준: `ue(0, 2.2, 89.6)` → `ue(0, 1.65, 86.5)` (런웨이 끝무대 `z ∈ [81, 92]`, `x ∈ [-6, 6]`, 데크 높이 `1.65 m` 중앙)
    - `half_deg` (`outer_cone_angle`): `18.0°` → **`8.5°`** (투사 거리 `37.9 m`에서 수직 반경 `5.66 m`로 `±6 m` 끝무대 안에 들어가며 `±9 m` 플로어 관객과 분리)
    - `inner`: `0.6` → **`0.25`** (`inner_cone_angle = 2.125°`, 웹 `penumbra = 0.8`의 소프트 엣지에 맞춰 조정)
    - `attenuation_radius`: `7200.0 cm` → **`4500.0 cm`** (`45 m`, 끝무대 너머 관객석 도달 전에 감쇠 종료)
    - 메인 무대 키 `Show_Key_0`, `Show_Key_1`도 웹 `penumbra = 0.85`에 맞춰 `inner = 0.20` 적용.
  - 웹 `src/three/rig.js` 참고: `Rig.light()`(`rig.js:340`)는 무빙 헤드 슬레이브 스포트에 `angle = min(1.0, f.angle * 1.15 + 0.02)`를 쓰지만, 런웨이 키 `washes`는 `concert-production.js:647`이 직접 `angle = 0.34`, `penumbra = 0.8`, `decay = 2`로 생성한다.
- **전/후 캡처 (A25 6열 4번, 28 s verse, QHD 2560×1440)**:
  - 전: `.ue5-local/captures/before/shots/ue-028.00-verse.png` (런웨이 좌우 플로어 관객이 밝은 노란·흰빛 원뿔 안에 크게 들어옴)
  - 후: `.ue5-local/captures/after/shots/ue-028.01-verse.png` (런웨이·끝무대 상단만 밝히고 좌우·전방 플로어 관객은 어둡게 유지됨)
  - 확대 비교: `.ue5-local/captures/compare/compare-4-runway.png`

---

### 항목 6) LED 스트로브·블라인더 발광 폭발·블룸·전방 짧은 빔

- **원인**:
  1. **빔 방향 90° 오차 버그**: `create_dome_show.py`에서 `SM_S2C_BeamVolume` 원뿔 메시는 `+X` 축으로 생성되지만, `Flash_blinder`/`Flash_strobe` 인스턴스 생성 시 `fwd = rot.rotate_vector(Vector(0, 1, 0))`로 위치만 이동하고 회전에는 `rot.rotator()`를 그대로 넘겼다. 그 결과 8개 플래시 빔이 객석(`fwd`)이 아니라 트러스 좌우 옆 방향(`+X`)을 향하고 있었다.
  2. **과도한 Softness와 낮은 레벨**: `Softness = 0.95`로 설정되어 `BEAM_HLSL`의 `scatter = lerp(0.94, 0.34, ...)`와 거리 감쇠 지수(`lerp(1.3, 2.0, 0.95)`)가 빛을 깎았고, `DriveFlashes`에서도 `Level = L * 0.13 / 0.09`로 극도로 낮춰져 있었다.
  3. **발광면 휘도 및 플래어 부재**: `M_S2C_FlashFace`의 HDR 배율이 `12.f`/`16.f` 수준이었고 `Show_PostProcess`의 `bloom_intensity`도 `0.26`으로 낮아, 웹 `src/three/render.js`의 `FlareField`(`starSprite`, `toneMapped: false`)처럼 트러스 위치에서 하얗게 눈부시게 터지는 글레어/블룸이 나오지 않았다.
- **바꾼 파일 및 값**:
  - `ue5/scripts/create_dome_show.py`:
    - `FLASH`: 블라인더 `("blinder", 0.36, 32.0, 90000.0, 0.35, 220.0)`, 스트로브 `("strobe", 0.48, 22.0, 75000.0, 0.30, 190.0)`
    - 빔 회전 수정: `rotation=rot.rotator()` → **`rotation=unreal.MathLibrary.make_rot_from_x(fwd)`**
    - 빔 파라미터: `Aperture = 0.35 / 0.30`, `Softness = 0.95 → 0.50`
    - 실광 볼류메트릭 산란: `Show_Blinder_*`, `Show_Strobe_*`에 `volumetric=0.35` 부여
    - **신규 머티리얼 `M_S2C_FlashFlare`** (`BLEND_ADDITIVE`, `MSM_UNLIT`, `MTP_BEFORE_DOF`) + `Show_Flash`의 `Flare_blinder` / `Flare_strobe` ISM(4개씩) 추가: 카메라를 향하는 빌보드에 코어·헤일로·수평/수직 아나모픽 스타 스트릭(웹 `starSprite` 대응)과 중심 화이트 클리핑을 넣고 `Lvl * 18.0` HDR 방출로 블룸 유도
    - `Show_PostProcess`: `bloom_intensity` `0.26 → 0.38`, `bloom_threshold = 1.2` 추가
  - `ue5/Source/Song2Concert/Public/Show/S2CShowDirector.h`, `Private/Show/S2CShowDirector.cpp` (`FindRig`, `DriveFlashes`, `Tick` 테스트용 `-S2CHitAt=`):
    - `FFlashBank::Flare` 바인딩 및 갱신
    - `DriveFlashes`: 빔 레벨 `L * (0.65f / 0.85f)`, 발광면 `I_DG1_47`/`I_DG1_49` 색상을 백색 쪽으로 보간(`0.45*L` / `0.55*L`)하며 HDR 배율 상향(`12f → 80f`, `16f → 130f`), `Flare` 커스텀 데이터(`Colour`, `L * 1.15f / 1.35f`) 구동
    - `-S2CHitAt=<초>` 커맨드라인 플래그 추가(재생 중 특정 곡 시점에 `Hit()` 호출 검증용)
- **전/후 및 웹 나란히 비교 (A25 6열 4번, QHD)**:
  - 전 (코러스 진입): `.ue5-local/captures/before/shots/ue-045.41-chorus.png` (트러스 발광·플래시 거의 안 보임)
  - 후 (코러스 진입 45.03 s): `.ue5-local/captures/after/shots/ue-045.03-chorus.png` (4개 유닛에서 하얀 발광 + 블룸 + 전방 짧은 빔이 터지며 44.61 s 프리코러스 끝 `ue-044.61-pre.png`의 필라멘트 예열도 웹과 대응)
  - 후 (HIT 25.07 s): `.ue5-local/captures/after/shots/ue-025.07-verse.png` (재생 중 `-S2CHitAt=25.0` 호출 시 4개 블라인더·스트로브가 하얗게 터짐)
  - 웹(`capture-web-show.mjs` 기준) 나란히 시트: `.ue5-local/captures/compare/pair-after-vs-web.jpg`
  - 전/후 비교 시트: `.ue5-local/captures/compare/compare-6-flash.png`

---

### 항목 7) 재생 중 스크린 뒤 타프·무대 LED 바 지직거림 (`-S2CFreezeAt=38`, QHD)

- **원인**:
  - **(a) 스크린 뒤 타프 (`I_masking_1..3`)**: 기존 `MI_instanced_material_75_e3ed6b`가 `BaseColorFactor = (1,1,1)` + 텍스처·노멀 맵(`Roughness = 0.9`)을 사용해, 80 m 거리에서 얇은 수직 주름이 TSR 지터 아래 스펙큘러·노멀 앨리어싱을 일으켜 좌우 스크린 뒤 막에 물결 무늬 플리커를 만들었다.
  - **(b) 무대 LED 바 (`S_LED_strips_1`) 및 기물 (`I_deck_led_housing_1..4`, `I_footlight_1..5`)**: `S_LED_strips_1`이 `MI_instanced_material_82_76582b` (`unlit`, 순백 `(1, 1, 1)` 휘도 `1.0`)로 어두운 무대·트러스 배경 위에서 서브픽셀 단위로 강하게 깜빡였고, 무대 가장자리 금속 기물들이 높은 금속성/낮은 러프니스로 하이라이트 지터(`stage props >0.02: 1.46 %`)를 유발했다.
  - *(실험 관찰)* 1차 시도에서 `M_S2C_LedStrip`에 법선 방향 WPO 팽창(`~6 cm`)을 넣었으나 트러스 LED 바가 `3 cm` 뒤의 트러스 코드와 겹치면서 Z-파이팅(`trusses above stage >0.02: 0.84 %`)이 생겨 WPO는 제거하고 Nanite를 유지하는 방향으로 확정했다.
- **바꾼 파일 및 값**:
  - `ue5/scripts/fix_dome_visuals.py`:
    - **신규 머티리얼 `M_S2C_StageDrape`** (`I_masking_1..3` 슬롯 0 지정): `BaseColor = (0.008, 0.008, 0.009)`, `Roughness = 1.0`, `Metallic = 0.0`, **`Specular = 0.0`**, 노멀맵 제거(무광 벨벳).
    - **신규 머티리얼 `M_S2C_LedStrip`** (`S_LED_strips_1` 슬롯 0 지정, Nanite 유지): 순백 `1.0` 대신 웹 `concert-production.js` `ledStrips` 수준에 맞춘 팔레트(`PalA`/`PalB`) 색조 및 절제된 발광 세기(`0.04 + (0.28 + 0.18 * Energy + 0.14 * Kick) * Show`).
    - **복제 머티리얼 인스턴스 `MI_S2C_Prop_<mesh>_<slot>`** (`I_deck_led_housing_1..4`, `I_footlight_1..5` 전용): `RoughnessFactor = max(기존, 0.78)`, `MetallicFactor = 기존 × 0.3` (공유 피스처 MI 오염 방지).
  - `DefaultEngine.ini`의 `r.ScreenPercentage=75`는 그대로 유지했다.
- **전체 화면 해상도(네이티브 100%, 2560×1440) 처방 비용 보고 (미적용)**:
  - `docs/ue5/HANDOFF.md` 실측 기준(QHD, 멈춘 장면): 내부 해상도 75%(1920×1080)에서 GPU **11.9 ms**인 데 비해, 네이티브 **100%(2560×1440)**는 GPU **18.6 ms**(`+6.7 ms`, 60 fps 예산 `16.67 ms` 초과)가 소모되므로 적용하지 않고 보고만 한다.
- **`temporal_noise.py` 전/후 수치 (QHD, `-S2CFreezeAt=38`, 동결 프레임만 사용)**:

| 영역 | 전 (`shots 03..11`, 9장) | 후 (`runs\20261125-002737`, 12장) | 변화 |
| --- | --- | --- | --- |
| `frame` | mean `0.0007`, p99 `0.0039`, `>0.02: 0.04 %` | mean `0.0006`, p99 `0.0030`, **`>0.02: 0.01 %`** | `-75 %` |
| `stage props (deck, equipment)` | mean `0.0027`, p99 `0.0249`, `>0.02: 1.46 %` | mean `0.0013`, p99 `0.0091`, **`>0.02: 0.22 %`** | **`-85 %`** (mean 절반, p99 `-63 %`) |
| `back wall / drapes` | mean `0.0008`, p99 `0.0041`, `>0.02: 0.02 %` | mean `0.0007`, p99 `0.0034`, **`>0.02: 0.01 %`** | `-50 %` |
| `trusses above stage` | mean `0.0011`, p99 `0.0073`, `>0.02: 0.04 %` | mean `0.0007`, p99 `0.0035`, **`>0.02: 0.00 %`** | **`-100 %`** |
| `roof` | mean `0.0006`, p99 `0.0024`, `>0.02: 0.00 %` | mean `0.0005`, p99 `0.0022`, **`>0.02: 0.00 %`** | `0.00 %` 유지 |
| `crowd near` | mean `0.0006`, p99 `0.0019`, `>0.02: 0.01 %` | mean `0.0006`, p99 `0.0020`, **`>0.02: 0.01 %`** | `0.01 %` 유지 |

- **전/후 히트맵 경로**:
  - 전: `.ue5-local/captures/before/noise/noise-heat.png` (`runs/20261124-235309` 동결 프레임 03..11)
  - 후: `.ue5-local/runs/20261125-002737/noise-heat.png`
  - 비교 이미지: `.ue5-local/captures/compare/compare-7-noise.png`

---

### 항목 8a) LED 스크린(월) 해상도 및 A25 선명도 개선

- **원인**:
  1. 메인 와이드 벽(`45×18.4 m`, 종횡비 `2.4457`)이 웹 데스크톱(`stage.js:71`, `W = 4096`)과 달리 `MakeScreenTarget` 기본 폭 `2048`(높이 `837`)으로 생성되고, `DecodeSleeve`도 `MaxSize = 1024`로 제한되어 있었다.
  2. `M_S2C_LedScreen`의 HLSL이 원거리(`fw >> 1`)에서도 UV를 5 mm 다이오드 셀 중심 `(floor(cell) + 0.5) / Pix`로 양자화한 뒤 박스 필터 밉을 그대로 샘플링해, `r.ScreenPercentage = 75` 환경의 A25(약 `120 m` 거리)에서 글자와 커버 경계가 무뎌 보였다.
- **바꾼 파일 및 값**:
  - `ue5/Source/Song2Concert/Public/Show/S2CScreenArt.h`, `Private/Show/S2CScreenArt.cpp`:
    - `DecodeSleeve` / `LoadSleeveFile` 기본 `MaxSize`: `1024 → 2048`
    - `MakeScreenTarget`: `Filter = TF_Trilinear`, `MipsSamplerFilter = TF_Trilinear`, `LODGroup = TEXTUREGROUP_World`, `LODBias = 0`, `AddressX = AddressY = TA_Clamp`
  - `ue5/Source/Song2Concert/Private/Show/S2CShowDirector.cpp` (`FindRig`):
    - 넓은 벽(`Aspect >= 2.0f`)에 `MakeScreenTarget(this, Aspect, 4096)` 적용(`4096×1675`), 좌우 윙 스크린은 `2048` 유지(`2048×2077`)
  - `ue5/scripts/fix_dome_visuals.py` (`M_S2C_LedScreen` HLSL):
    - 원거리 연속 UV 보간: `float2 sampleUv = lerp(suv, uvc, smoothstep(0.35, 1.0, fw));`
    - 밉 샤프닝: `Texture2DSampleGrad(Art, ArtSampler, sampleUv, gx * 0.60, gy * 0.60)`
- **GPU·메모리 비용 보고**:
  - **VRAM (렌더 타깃 3면 이론치)**:
    - 기존(`2048` × 3면, `RGBA8` + mip `~1.33×`): 메인 `2048×837` (`~9.15 MB`) + 윙 2면 `2048×2077×2` (`~45.25 MB`) ≈ `54.4 MB`
    - 변경 후(메인 `4096×1675`, 윙 `2048×2077×2`): 메인 `~36.60 MB` (`+27.45 MB`) + 윙 `~45.25 MB` ≈ `81.85 MB` (**상주 RT VRAM +27.45 MB**, `DrawScreen` 일시 커버 텍스처도 최대 `1675²`로 `+7.9 MB` 일시 증가)
    - 패키지 실측 전체 VRam (`stat unit`, QHD `t=38`): `1.68 GB → 1.75 GB` (`+0.07 GB`, `7.07 GB` 가용 중 여유 충분)
  - **GPU 프레임타임 비용**: `DrawScreen`은 트랙 로드 시 1회만 실행되므로 매 프레임 드로우 비용 증가는 0이며, 4096 RT 트릴리니어 샘플링 비용도 전체 GPU 타임(아래 2절: `14.38 ms → 13.78 ms`) 내에서 부하가 관찰되지 않았다.
- **전/후 캡처 (A25 6열 4번, QHD 1:1 원본 픽셀 크롭 2× 확대 비교)**:
  - 전: `.ue5-local/captures/before/shots/ue-028.00-verse.png`
  - 후: `.ue5-local/captures/after/shots/ue-028.01-verse.png`
  - 1:1 비교 이미지: `.ue5-local/captures/compare/compare-8a-screen.png` (`NOW PLAYING`, `pop-structure-44k`, `blue room sessions.` 글자 및 `SIDE A / BLR 024` 선명도 개선 확인)

---

## 2. QHD GPU 프레임타임, 자동화 테스트, 최종 패키지

### QHD (2560×1440, `r.ScreenPercentage=75` / 1920×1080) `stat unit` 전/후

| 장면 (A25 6열 4번) | 전 (패키지 `20261124-231146-909-15508`) | 후 (패키지 `20261125-002508-502-28864`) |
| --- | --- | --- |
| **동일 동결 프리코러스 (`-S2CFreezeAt=38`)** | `runs\20261124-235309\printwindow-03.png`: **GPU `14.38 ms`**, Frame `17.29 ms`, VRam `1.68 GB`, Draws `92` | `runs\20261125-002737\printwindow-05.png`: **GPU `13.78 ms`**, Frame `15.54 ms`, VRam `1.75 GB`, Draws `95` |
| **라이브 재생(코러스 종료 직후 구간, `printwindow.png`)** | *(이전 라이브 벌스 `20261124-235028`: GPU `11.13 ms`, Frame `12.06 ms`)* | `runs\20261125-002956\printwindow.png`: **GPU `11.82 ms`**, Frame `13.74 ms`, VRam `1.66 GB`, Draws `91` |

- QHD 60 fps 예산(`16.67 ms`) 이내 유지 확인 (`13.78 ms` / `11.82 ms`).

### 자동화 테스트 7개 (`Automation RunTests Song2Concert; Quit`)

최종 에셋·C++ 수정 후(`fix_dome_visuals.py` 재실행 직후) `UnrealEditor-Cmd.exe` 헤드리스 실행 결과 **7/7 Success (`EXIT CODE: 0`)**:
1. `Song2Concert.Analysis.SongMapVectors`: **Success**
2. `Song2Concert.Audio.Decode`: **Success**
3. `Song2Concert.Audio.Equalizer1kHz`: **Success**
4. `Song2Concert.Audio.PlaybackClock`: **Success**
5. `Song2Concert.Audio.TrueStereoImpulse`: **Success**
6. `Song2Concert.Show.Palette`: **Success**
7. `Song2Concert.Show.TrackMeta`: **Success**

### 최종 패키지
- **패키지 폴더**: `.ue5-local\packages\20261125-002508-502-28864` (`Windows\Song2Concert.exe`, BuildCookRun `126.83 s`, `ExitCode=0`)

---

## 3. 못 한 것과 판단이 필요한 것

1. **`Run-Packaged.ps1`의 `MainWindowHandle` 선택 이슈 (임시 스크립트 추가)**:
   - 기존 `Run-Packaged.ps1`은 수정 금지 범위는 아니나 안전을 위해 건드리지 않고, 새 스크립트 `ue5/scripts/Run-PackagedSafe.ps1`를 추가해 측정했다.
   - 원인: 현재 빌드(`a7cb609` 이후)의 `Song2Concert.exe`가 `50×50` 크기의 빈 제목 창 2개를 띄워 `.NET Process.MainWindowHandle`이 `2560×1440` 게임 창 대신 `50×50` 창을 잡는 현상이 있다(이 때문에 기존 `Run-Packaged.ps1`은 `50×50` 검은 화면을 찍고 종료 90초 타임아웃이 발생). `Run-PackagedSafe.ps1`은 `EnumWindows`로 가장 큰 가시 창(`2560×1440`)을 찾아 `PrintWindow` 및 `WM_CLOSE`를 보내 6–8초 내 정상 종료(`ExitCode=0`)하도록 했다. 추후 `Run-Packaged.ps1`에 이 로직을 합치거나 `App/` 측 빈 50×50 창 원인을 확인하는 것을 권장한다.
2. **코러스 진입 (`45.03 s`) 천장 위 무버 풀**:
   - `ue-045.03-chorus.png` 중앙 상단 천장에 `Show_Mover_*` 스폿이 천장을 향할 때 생기는 작은 둥근 풀이 하나 보인다(기존 `S2CShowDirector.cpp:1045` 로직의 `0.22f` 감쇠 결과). 블라인더·스트로브와는 무관하지만 더 줄일지 여부 판단이 필요하다.
3. **무대 LED 바(`S_LED_strips_1`) 밝기/두께 균형**:
   - WPO 팽창 시 트러스 코드와 Z-파이팅이 발생해 WPO를 제거하고 팔레트 색조(`0.04 + ...`)로 낮췄다. `trusses above stage` 지직거림은 `0.00 %`로 완전히 사라졌으나, 트러스 LED 바가 이전 순백(`1.0`)보다 훨씬 차분해졌다. 웹의 `holdAtDistance`처럼 보이게 하려면 `S_LED_strips_1` 메시 자체를 트러스 코드 앞쪽으로 살짝 더 띄우는(또는 별도 오프셋 적용) 방식이 필요하다.
4. **패키징 동시성 확인**:
   - 작업 중 `ue5-first-session` 워크트리에서 `AutomationTool`이 실행 중일 때는 UAT 단일 인스턴스 잠금으로 대기 후 실행했다. 최종 패키지 `20261125-002508-502-28864`와 모든 검증은 최신 상태이며, `git commit`/`push`/브랜치 변경 없이 워크트리에 남겼다.
