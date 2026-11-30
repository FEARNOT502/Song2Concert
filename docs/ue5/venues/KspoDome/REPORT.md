# KSPO DOME GENERAL UE 이식

웹 `gymnastic-arena` · `general`의 피커 기본 FOH(눈 `[0, 2.41, 24.6]`m, 목표 `[0, 6.894, -17]`m, 수직 FOV 56°)를 기준으로 한다. 스크립트 틀은 Codex의 아레나 이식(`docs/ue5/venues/Arena/`, `ue5/scripts/venues/Arena/`)을 복사해 KSPO에 맞췄다.

웹 원본에는 아직 main에 병합되지 않은 KSPO 수정 `codex/kspo-concourse-connection`(`01a10b9`, 1F 교차 통로와 2F 첫 단 사이 바닥, 19구역 뒤 단, 360 FOH 비계 연결)이 포함되어 있다. 이 브랜치(`claude/ue5-kspo`)에서 병합해 내보냈다.

## 웹 내보내기

- 좌석: 판매석 카탈로그 9,952곳, 49블록(`kspo-seats.json`), 피커 지도(`kspo-block-map.json`), FOH와 카메라(`kspo.ue.json`, FOH 데크 `GYM_FOH.general`).
- 장면: `structure.glb` 189 MB, `instanced.glb` 11 MB. 스탠드 의자 11,357개(1F 3,770 + 2F 7,587, `verify:gym-seats` 도면 수와 같음)와 플로어 의자 2,692개가 웹 `venue.seats` 14,049개와 일치한다.
- 큰 GLB를 브라우저에서 Node로 한 번에 넘기면 Playwright가 본문을 문자열 하나로 넘기다 `ERR_STRING_TOO_LONG`로 실패한다. 64 MB 조각(`?part=i`)으로 나눠 저장하게 고쳤다.
- 관객 9,952명과 팬라이트, 키 라이트 4개(`rig-lights.json`), 메인 LED 1면(30.4 × 10.9 m) 참조 이미지.

## UE 조립

`ue5/scripts/venues/KspoDome/Run-Pipeline.ps1`이 아래 단계를 커맨드렛으로 차례로 실행하고, 실패하면 멈춘다.

| 단계 | 결과 |
| --- | --- |
| `import_scene.py` | 구조물 메시 482, 인스턴스 원형 389, 텍스처 322 |
| `fix_collision.py` | 구조물 482개의 Nanite 대체 메시를 원본 100 %로(`fallback_target = PERCENT_TRIANGLES`). 도쿄 돔에서 걷기 충돌에 구멍이 났던 원인과 같다 |
| `convert_materials.py` | 슬롯 lit 857, unlit 16, screen 1, MI 270 |
| `assemble_map.py` | `/Game/Maps/KspoDome`: 구조물 액터 482, HISM 389, 인스턴스 49,438, 하우스 스폿 18, FOH 카메라 |
| `create_crowd.py` | 관객 9,952명, HISM 16 |
| `create_show.py` | 빔 47, 스폿 31, 워시 21, PAR 13, 블라인더 6, 스트로브 4, 키 라이트 4(11,800 cd), 팬라이트 9,952, 디렉터 |
| `create_screens.py` | LED 1면, 사각 조명 1 |

`DefaultGame.ini`에 `+MapsToCook=(FilePath="/Game/Maps/KspoDome")`를 더했다.

## 재생 중 천장 소등

- 첫 패키지에서 재생 중 천장 격자 전체가 밝게 떠 있었다. 웹은 거의 검다.
- 스폿 조명과 GI를 꺼도 밝기가 같았다. 조명이 아니라 재질 자체의 발광이었다.
- 웹은 지붕 하부, 흡음 배플, 철골의 발광을 하우스 값에 곱하고(`gymnastic-arena.js` `roof()` `update(house)`), 하이베이 렌즈는 `0.05 + 5.5 × house`로 줄인다.
- 아레나에서 가져온 규칙은 인스턴스 메시(`I_*`)의 발광을 장비 표시등으로 보고 재생 중에도 켜 둔다. KSPO의 철골, 배플, 렌즈는 인스턴스 메시라 계속 빛났다.
- `show_level_for`에 건물(building) 역할의 발광 재질은 재생 중 0, 건물의 HDR unlit 렌즈는 0.05/5.55 규칙을 더했다.
- 같은 verse 시점 화면 위쪽 천장 영역의 평균 밝기: 수정 전 41.9 → 수정 후 6.9(0–255). 웹은 빔과 HUD를 포함해 28.5다.

## 패키지와 비교

- Win64 Development `20261126-001027-833-16060`. `/Game/Maps/KspoDome`을 열고 WAV를 재생했다.
- 같은 곡 시점 비교(`pop-structure-44k.wav` 20·42·52초) 결과는 다음 두 파일이다.
  - 수정 후: `.ue5-local/captures/kspo/pair-foh-roofdark.jpg`
  - 수정 전: `.ue5-local/captures/kspo/pair-foh.jpg`
- 무대, LED, 트러스, 스탠드, 관객 배치가 대응한다.
- 남은 차이:
  - UE의 트러스 LED 바는 흰색으로 밝고, 웹은 보라색이다.
  - UE 화면이 웹보다 조금 더 확대돼 보인다(같은 FOV 56°).
  - 웹은 HUD가 함께 찍혔다.

## 이후 수정 (2026-11-26)

- **좌석 색**: 웹 좌석은 인스턴스별 색(6색 모자이크)인데 아레나에서 가져온 맵 조립이 인스턴스 색을 버렸다. `assemble_map.py`가 쇼가 구동하지 않는 HISM의 인스턴스 색을 커스텀 데이터 0..2로 넣고, 베뉴 재질 `M_KspoInstanceColor`(BaseColorFactor × 인스턴스 색, 양면)를 쓴다. 스탠드 11,357석에 6색. FOH 시점에서는 멀고 관객에 가려 눈으로는 확인하지 못했다.
- **2F 라이저 틈(웹·UE)**:
  - 2F 13열 바닥(9.73 m)과 최상단 단 첫 판(반지름 57.1 m, 9.95 m부터) 사이 세로 면이 22 cm 비어 있었다. 25~42섹션 뒷줄에서 아래 콘코스 조명이 흰 띠로 보였다.
  - `gymnastic-arena.js`에 라이저 띠(57.1–57.25 m, 9.70–9.96 m)를 더했다.
  - 웹 수평 광선 측정(`.ue5-local/probe/kspo-risers.mjs`)으로 13열 틈이 없어진 것을 확인했다. 보미토리 가장자리 4열 좌석 10곳에 작은 틈이 남아 있다.
- **걷기**: `codex/ue5-first-session`(`eb073d5`)을 병합했다. 점프 제거, 인스턴스 메시 무시, 눈높이 1.71 m가 들어갔다. 그 전 KSPO 패키지는 예전 걷기 코드라 플로어에서 튀었다.
- **자동화**: 에디터 커맨드렛 7/7 Success(`.ue5-local/logs/kspo-automation.log`).
- 당시 QHD GPU 중앙값은 로딩 직후 70프레임에서 12.37 ms였다. 재생이 안정된 뒤의 재측정은 아래에 기록했다.

## 360 (`/Game/Maps/KspoDome360`)

- 웹 `gymnastic-arena` · `360`의 FOH(19구역 콘솔 데크 `[0, 4.86, -38.6]`)를 기준으로 했다. 스크립트는 `docs/ue5/venues/KspoDome360/`, `ue5/scripts/venues/KspoDome360/`에 있다.
- GENERAL과 이름·재질이 같은 메시 126개는 다시 내보내지 않고 `/Game/Porting/KspoDome`의 것을 쓴다(아레나 360 방식).
- 좌석 11,210석(6색). 플로어는 스탠딩이라 의자가 없고, `venue.seats`의 S1~S6 대표점 6개는 검사에서 뺀다. 관객·응원봉 16,813, 빔 64, 스폿 49, 워시 28, 블라인더 8, 스트로브 4, LED 12면.
- 기존 패키지 `20261126-014828-663-2832`에는 GENERAL과 360이 들어 있다. 수정 전 비교 시트는 `.ue5-local/captures/kspo-360/pair-foh.jpg`에 있다.
- GENERAL과 보정한 360이 들어 있는 Win64 Development 패키지는 `20261129-213322-695-13724`다. 360은 `assemble_map`, 관객, 쇼, LED 순서로 다시 조립했다. 커맨드렛은 작업 트리의 파일 DDC를 사용했고, 패키징은 UAT 뮤텍스 해제 후 완료됐다.

### 재생 중 스탠드 조명

- 웹 KR1의 무버는 길이 64 m의 빔 볼륨을 쓰며, 실제 쇼 스폿은 무대를 향한 키 4개다. 웹 블라인더·스트로브는 빔, 플레어, 발광면과 관객 셰이더로 섬광을 표현한다. 기존 UE에는 블라인더 8개(90,000 cd)와 스트로브 4개(75,000 cd)에 감쇠 반경 70 m의 실제 스폿이 더 붙어 있었다.
- 기존 패키지에서 스폿 표시를 끄면 코러스의 스탠드 과다 조명이 크게 줄었다. 노출 적응을 끈 20초대 벌스의 좌우 평균도 27.4에서 15.1로 내려갔다. 코러스의 직접광과 어두운 구간에서 올라가는 노출을 함께 보정했다.
- 360 조립 스크립트에서 플래시의 실제 스폿 생성을 제거했다. 빔과 플레어 큐는 유지했다. 키의 웹 기준 11,800 cd, 조준점, 바깥 원뿔 반각 28.1°와 페넘브라는 유지하고 UE 감쇠 반경을 인필드에 맞춰 38 m로 제한했다. 베뉴 후처리 볼륨을 수동 노출 EV100 0으로 설정했다.
- 양쪽 스탠드 사각형(정규화 좌표 x 0.05–0.31/0.69–0.95, y 0.52–0.62)의 표시 휘도를 0–255로 평균했다. 수정 전 수치는 42.00·52.06초, 수정 후와 웹은 UE에 저장된 42.05·52.02초에 맞췄다.

| 시점 | UE 수정 전 좌 / 우 / 평균 | UE 수정 후 좌 / 우 / 평균 | 웹 좌 / 우 / 평균 |
| --- | ---: | ---: | ---: |
| 42초 프리코러스 | 41.7 / 40.4 / 41.0 | 7.0 / 3.7 / 5.4 | 18.7 / 38.5 / 28.6 |
| 52초 코러스 | 168.2 / 134.7 / 151.4 | 41.7 / 15.6 / 28.7 | 84.3 / 127.5 / 105.9 |

수정 후 스탠드 벽과 객석의 흰색·주황색 직광 띠가 사라졌다. 웹은 42초에 우측을 지나는 빔, 52초에 좌우 객석 앞을 가로지르는 넓은 흰 헤이즈가 더 밝다. 표에는 그 헤이즈도 포함되므로 화면 평균의 일치는 아직 남았다. 공용 디렉터의 빔 경계는 도쿄 돔 기준으로 음의 길이 방향을 −35 m에서 자른다. KSPO 360은 FOH만 해도 같은 방향으로 −38.6 m에 있으며, 사방 객석을 향한 웹 빔 큐와 베뉴 경계를 연동해야 한다.

### FOH 카메라 구도

- 웹 피커에서 실제 렌더 카메라, `walker.home`, `venue.camera.pos/target`를 대조했다. 눈은 `[0, 6.46, -38.6]` m, 조준점은 `[0, 9.198, 0]` m, 수직 FOV는 56°다. QHD 내보내기에서 세 기준이 일치했다.
- 내보내기는 실제 월드 카메라를 기록하고 시점이 피커 FOH에서 벗어나면 실패한다. UE는 `kspo-360.ue.json`의 눈과 조준점으로 `FOH_Camera`를 배치하고, 16:9에서 수평 FOV로 변환한다.
- 기존 시트는 웹 프레임의 상하 18.5%를 자른 뒤 16:9로 늘렸다. 자르지 않은 양쪽 프레임에서는 LED, 무대, 하단 콘솔 데크가 같은 위치에 보인다. 하단의 웹 RTA와 Lighting cues는 장면 안 FOH 모니터에 표시된다.
- 수정 후 전체 프레임 비교 시트는 `.ue5-local/captures/kspo-360/pair-foh-recheck-full.jpg`다. UE의 20.05·42.05·52.02초에 맞춰 웹 앱 HUD를 숨겨 찍고, 양쪽을 같은 비율로 축소했다. 수정 전 전체 프레임은 `.ue5-local/captures/kspo-360/pair-foh-full-before.jpg`다.

### QHD GPU 재측정

RTX 2070, 2560×1440에서 `pop-structure-44k.wav`를 재생했다. `-csvCaptureFrames=5000 -csvGpuStats`로 수집하고, 로그의 곡 시각과 CSV의 누적 프레임 시간을 맞춰 분석이 끝난 재생 20–50초의 `GPUTime`을 집계했다.

| 맵 | 실행 | GPU 중앙값 | 평균 | 표본 |
| --- | --- | ---: | ---: | ---: |
| GENERAL | Win64 Development `20261126-014828-663-2832` | 11.63 ms | 11.96 ms | 1,286프레임 |
| 360 | Win64 Development `20261129-213322-695-13724` | 11.12 ms | 11.45 ms | 1,440프레임 |
| 360 | 수정 후 에디터 `-game` | 12.03 ms | 12.17 ms | 1,225프레임 |

두 Win64 패키지의 게임 바이너리 SHA-256은 같다. CSV와 실행 로그는 GENERAL의 `.ue5-local/captures/kspo/recheck-qhd/`, 360 패키지의 `.ue5-local/captures/kspo-360/recheck-qhd/`, 360 에디터의 `.ue5-local/captures/kspo-360/recheck-qhd-editor/`에 있다. 에디터 자동화 `Song2Concert` 7/7이 통과했다(`.ue5-local/logs/kspo-recheck-automation.log`).

## 3단계 보정 (관객 림·워시, 360 빔·밝기)

- **관객 림·워시(`a6f31e45`)**: `/Game/Porting/Show/MPC_S2CShow`의 `CrowdRim`, `CrowdRimColor`, `CrowdWash`, `CrowdAmb`, `CrowdStage`와 `/Game/Porting/Materials/M_S2C_Person`(`CrowdRimWash`)을 연결해 `KspoDome`·`KspoDome360` 모두 전경·보울 관객 실루엣에 웹과 같은 림·워시·블라인더 반응이 들어간다.
- **KSPO 360 빔 교차·밝기(`966e9758`)**:
  - `S2CShowDirector::HandleSongLoaded`가 빈 아티스트 폴백을 `"your file"`로 맞춰 `pop-structure-44k.wav`의 `MakeLook` 결과(`sticks=1, col=2, move=3, pace=1.0, hit=0`)를 웹과 일치시켰다.
  - `ConfigureRoundCues`에서 `KspoDome360` 상부 기구는 웹의 사방위/장변 `House` 월드 조준을 유지(`SectorCue.Reset()`)하고 중앙 열 `[44..50]`을 `Group = 12, BeamGain = 0.50f`로 분리했으며, `bFloor` 기구 회전 제외, `bDelay` `Lift = 1.0f / BeamGain = 0.58f` 고정, `Wash` `BeamGain = 0.0f`로 코러스 52초 중앙 LED 앞 X자 교차를 웹과 맞췄다.
  - `ue5/scripts/venues/KspoDome360/create_show.py`에서 전용 `/Game/Porting/KspoDome360/Materials/MI_S2C_Beam`(`BeamIntensity = 0.62`), `Show_LocalHaze_*` 감쇠(`0.025 / 0.020`), `Show_PostProcess` 노출 바이어스 `0.12`를 적용해 프리코러스·코러스 빔 과노출과 안개를 줄였다.
- **검증 및 남은 차이**:
  - Win64 패키지(`20261130-204351-860-30800`) 비교 시트 `.ue5-local/captures/stage3-final/KspoDome/pair-full.jpg`와 `.ue5-local/captures/stage3-final/KspoDome360/pair-full.jpg`에서 52초 코러스 중앙 LED 앞 빔 교차 및 관객 림·워시 일치를 확인했다.
  - 웹 `src/three/show.js:282`의 `60 / bps` 조건 때문에 42초 프리코러스 웹 캡처에서는 무버가 꺼져 있고, UE에서는 `-Z` 측 빔 일부가 FOH 근처를 통과해 LED 박스 상단에 약한 헤이즈가 남는다.

## 아직 하지 않은 것

- 걷기 프로브(보미토리·콘코스): 웹은 카메라가 콘코스 안에 있을 때만 콘코스 조명을 켜는데(`gymnastic-bowl.js` `update`), UE에는 아직 이 동작이 없다.

## Claude Code(프레임워크)에 요청

- 베뉴 선택에 KSPO의 카탈로그, 블록 지도, FOH 데크(`fohDeck`)를 연결하고, 런타임 FOH 복귀는 `kspo*.ue.json`의 카메라를 사용한다. 현재 디렉터의 FOH 이동은 도쿄 돔 값이다.
- 360 리그의 사방 큐, 베뉴별 빔 경계, 플래시 발광면과 무버 외형 바인딩을 연결한다. 현재 디렉터는 도쿄 돔 경계와 메시 이름을 사용한다.
- 360 FOH 모니터에 인스턴싱을 지원하는 베뉴 재질을 연결한다. 패키지에서 `I_foh_6`과 `I_foh_8`의 화면 재질 사용 플래그 경고가 남는다.
- 카메라가 콘코스·보미토리 안에 있을 때 그 구역 조명을 켜는 동작(웹 `inside(f.cam)`).

## 재현

1. `node ../../node_modules/vite/bin/vite.js build --configLoader native`
2. `docs/ue5/venues/KspoDome/`의 `export-seats.mjs`, `export-scene.mjs`, `export-crowd.mjs`, `export-rig.mjs`, `export-screens.mjs`
3. `Build.bat Song2ConcertEditor Win64 Development -Project=<worktree>\ue5\Song2Concert.uproject`(새 워크트리라면)
4. `ue5/scripts/venues/KspoDome/Run-Pipeline.ps1`. 일부만 다시 돌릴 때는 `-From <단계>`. `assemble_map`은 맵을 비우고 다시 만들기 때문에, 그 뒤 단계(관객, 쇼, 스크린)도 함께 다시 돌려야 한다.
5. `ue5/scripts/Package-Win64.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.8'`
