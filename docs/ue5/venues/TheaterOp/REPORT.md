# 시어터 OP SEATING UE 이식

웹 `theater` · `op`의 피커 기본 좌석인 **1F 9열 23번**을 기준으로 한다. 이 모드는 오케스트라 피트를 덮고 OP 열을 연다. 무대는 밴드와 LED 스크린이 있는 콘서트 무대다. Codex가 웹 내보내기까지 하고 넘긴 작업을 Claude Code(서브에이전트)가 이어서 마무리했다.

## 웹 변경: 콘서트 무대의 비계 타워 제거

사용자 요청으로 OP SEATING 무대 위의 계단과, 그 계단이 붙어 있던 구조물을 웹과 UE에서 모두 없앴다.

- 대상은 LED 스크린 양옆 `x = ±5.2 m`, `z = −2.6 m`에 있던 강철 비계 타워 두 개다. 기둥 4개, 3.0 m·5.6 m 높이의 발판 2개와 난간, 그리고 안쪽으로 오르는 8단 계단으로 이루어져 하나의 메시로 합쳐져 있었다. 타워 기둥에 달린 작은 구형 실용등 4개(`practical`, 3.4 m·6.0 m)와 그 플레어도 함께 빠진다.
- 코드는 `src/three/venues/theater.js`의 `buildTheater()` 한 곳이다. 타워를 만드는 `for (const side of [-1, 1]) { … }` 루프를 `if (!concert)`로 감쌌다(`concert = ctx.mode === 'op'`). OPEN PIT는 실험실 세트(`theaterLab`)를 쓰므로 이 블록에 들어오지 않는다. 실험실을 불러오지 못했을 때의 대체 무대에서는 타워가 그대로 남는다. 다른 베뉴는 이 파일을 쓰지 않는다.
- 처음에는 계단 8단만 뺐다가 후속 요청에 따라 타워 전체를 뺐다. 최종 변경은 위의 조건 한 줄이다.
- 웹 확인: 같은 곡 시점(20·42·52초)의 변경 전후 캡처에서 타워·계단·실용등만 사라졌다. 밴드, 스크린, PA, 바닥 장비는 그대로다. 비교 이미지는 `.ue5-local/captures/theater-op/stairs/web-before-after-towers-20.png`에 있다.
- 장면을 다시 내보내 일반 메시가 307개에서 301개로 6개 줄었다(타워 2, 실용등 4). 인스턴스 원형 176개와 인스턴스 4,207개는 같다.

## 웹 내보내기

- 시어터 OP 모드에서 좌석·층별 피커·카메라 자료를 내보냈다. 피커는 총 1,766곳으로 1F 1,066석, 2F 430석, 3F 270석이다. 추가 피트 좌석은 `OP 1` 23석, `OP 2` 26석, `OP 3` 27석이다.
- 관객 1,478명과 통로 표시점 76개를 내보냈다(`export-crowd.mjs`). 관객은 도쿄 돔 UE의 앉은 관객 메시 네 가지(`P_h0_seated`~`P_h3_seated`)를 읽기만 한다. 웹의 배치·회전·크기와 개인별 색 7개 값을 적용한다.
- `export-rig.mjs`는 OPEN PIT와 같은 방식으로 고쳤다. 정지 상태와 재생 상태(객석등 0)를 둘 다 기록한다. 광원 40개와 빔 38개가 나왔다.
- `export-screens.mjs`로 LED 화면 1면(12.4 × 6.975 m, 16:9, 밝기 1.3)의 참조 이미지를 내보냈다.

## UE 조립과 검증

- 임포트: 구조 메시 125개(타워 제거 후), 인스턴스 원형 176개. 재질 변환에서 전용 MI 117개를 만들고 반투명 슬롯 1개를 Nanite에서 제외했다.
- 맵 `/Game/Maps/TheaterOp`: 구조 액터 125개, HISM 176개에 인스턴스 4,207개를 배치했다. 좌석 인스턴스 3,496개는 의자 1,748개(두 파트)와 일치한다. 피커의 1,766곳에는 휠체어 공간 18곳이 포함된다. 객석 다운라이트 11개에 `S2C.HouseSpot`을 붙였다.
- 관객 1,478명을 4개 HISM에 배치했다.
- 쇼(`create_show.py`)는 OPEN PIT 방식으로 바꿨다. 재생 중 꺼지는 벽·발코니·천장·막 광원 21개(사각 4, 점 11, 스폿 6)는 스폿 32개로 옮기고 `S2C.HouseSpot`을 붙였다. 재생 중 켜지는 무대 스폿 6개(정면 2, 워시, 백라이트, 3F 추적등 2)에는 `S2C.StageSpot`을 붙였다. LED 화면의 사각광원은 `create_screens.py`가 `S2C.ScreenLight`로 따로 만든다. 그 밖에 빔 38개, 통로 표시점 76개, 헤이즈, PPV, 디렉터를 배치했다.
- 재질 발광 규칙(`convert_materials.py`의 `show_level_for`)은 웹 `theater.js`의 `update()`를 따른다. 천장·발코니 램프와 무대 앞 스트립은 객석등과 함께 꺼진다. 피난 표지, 텍스처 표지, LED 화면과 그 액센트 테두리, 밴드 장비의 상태 LED는 유지된다. 조명기 렌즈 인스턴스(`I_Mesh_*` 흰색 MeshBasic)는 재생 중 0.03이다. Codex가 아레나에서 복사한 규칙은 인스턴스 메시(`I_*`)를 모두 켜 두었다. 그래서 건물 발광이 재생 중에도 남았다.

### 걷기 충돌

`fix_collision.py`를 새로 만들었다. 구조 메시 124개의 Nanite 폴백을 `PERCENT_TRIANGLES` 100%로 바꿨다. 반투명이라 Nanite가 꺼진 1개는 그대로 두었다. 큰 메시의 폴백 삼각형이 늘어난 것을 로그에서 확인했다. 예를 들어 `S_Mesh_68`은 1,002개에서 12,144개, `S_Theater_continuous_acoustic_ceiling_2`는 256개에서 5,040개로 늘었다. 로그는 `.ue5-local/logs/theaterop-claude-fix_collision.log`다. 패키지 안에서 직접 걸어 다니며 바닥 구멍을 확인하지는 않았다.

### 빔과 노출

- 첫 패키지에서 UE는 웹보다 훨씬 밝았다. 같은 시점의 선형 밝기를 비교하면 스크린 위 영역이 약 7.8배, 백라이트 빔 영역이 9~25배였다. 측면 붐 조명(웹 빔 세기 0.026)도 UE에서는 하얀 부채꼴로 보였다.
- 원인은 빔 셰이더가 아니라 노출이었다. 웹은 고정 노출(`grade.exposure 1.25`)로 그리지만, UE의 자동 노출은 어두운 객석에서 화면을 크게 끌어올렸다. 패키지 맵에 `r.ExposureOffset -2.7`을 주자 스크린 1.2배, 스크린 위 0.69배로 웹에 가까워졌다. 측면 부채꼴도 사라졌다. PPV의 `auto_exposure_bias`로 옮겨 보니 같은 −2.7이 커맨드 변수보다 1.5–2배 어두웠다. 그래서 최종값은 −2.0이다.
- 공용 `M_S2C_Beam`은 돔 기준(`BeamIntensity 0.68`)이다. 시어터 웹의 방 `beamGain`은 0.3, 돔은 0.41이다. 그래서 베뉴 MI `/Game/Porting/TheaterOp/Materials/MI_TheaterOp_Beam`을 만들어 `BeamIntensity 0.50`(= 0.68 × 0.3 / 0.41)을 적용했다. 빔의 폭·부드러움·길이는 웹 내보내기 값 그대로다. 공용 마스터와 C++은 고치지 않았다.

## 패키지

- 최종 Win64 Development 패키지는 `20261126-014846-791-35356`이다. `/Game/Maps/Theater`와 `/Game/Maps/TheaterOp`이 함께 들어 있다. `Package-Win64.ps1`(`-WaitForUATMutex`) BuildCookRun 242.00초, UAT 종료 코드 0이다. `DefaultGame.ini`에 `+MapsToCook=(FilePath="/Game/Maps/TheaterOp")` 한 줄을 더했다.
- 같은 날 중간 패키지 `20261126-002256-830-35676`(타워 제거 전), `20261126-011623-750-3964`(노출 보정 전), `20261126-013227-537-34872`(노출 −2.7)를 거쳤다. 모두 종료 코드 0이다.
- `/Game/Maps/TheaterOp`을 열어 WAV를 재생했고 게임과 부트스트랩이 종료 코드 0으로 끝났다.

## QHD GPU

- 최종 패키지, RTX 2070, QHD(2560×1440) 창, 내부 렌더 75%(1920×1080), 재생 중 `stat unit`에서 **GPU 10.30 ms**를 기록했다. 같은 프레임의 Frame은 19.91 ms, Draw는 20.07 ms다. 같은 PC에서 다른 작업 트리의 KSPO 작업이 돌고 있어 CPU 쪽 값은 흔들릴 수 있다. 캡처는 `.ue5-local/runs/20261126-020234/printwindow.png`, 두 맵을 모은 확대본은 `.ue5-local/runs/qhd-final-stat.png`다.

## 자동화

- 에디터 커맨드렛(`UnrealEditor-Cmd … -nullrhi -ExecCmds="Automation RunTests Song2Concert; Quit"`)에서 `Song2Concert` 자동화 **7/7 Success**, `TEST COMPLETE. EXIT CODE: 0`이다. 테스트 전 엔진 시작 구간에 `Condition failed` 15줄이 있다(이전과 같음). 로그는 `.ue5-local/logs/theater-claude-automation.log`다.
- 패키지 exe로 돌리면 테스트가 3개만 잡힌다. 그중 `SongMapVectors`와 `Palette`는 패키지에 없는 `docs/ue5/analysis/vectors/*.raw`와 `docs/ue5/palette/expected.json`을 찾지 못해 실패한다(종료 코드 −1). 콘텐츠 문제가 아니라 테스트 자료 경로 문제다. 이전 보고들도 에디터에서 7/7을 쟀다.

## 웹 비교 조건

- 웹은 896×504 데스크톱 레이아웃과 웹 기본 저품질 프리셋이다. 타워를 뺀 빌드에서 실제 WAV(`pop-structure-44k.wav`)를 재생하고 20초(verse), 42초(pre), 52초(chorus)를 그렸다. UE는 1600×900, `-S2CNoHud`이며 디렉터가 같은 곡 시각에 찍었다(20.02 / 42.01 / 52.02초).
- 최종 시트는 `.ue5-local/captures/theater-op/pair-final.jpg`다. 노출 보정 전 시트는 `.ue5-local/captures/theater-op/pair-claude.jpg`다. 원본은 `web-notowers/`와 `ue-final/`에 있다.
- 최종 UE 캡처에서 스크린 양옆의 타워·계단·실용등이 없다. 무대, 밴드 장비, 스크린 아트, 백라이트 빔 8개와 그 색 배열, 객석 실루엣이 웹과 같은 구도로 맞는다.
- 선형 평균 밝기는 웹 대비 스크린 1.03–1.07배, 백라이트 빔 구역 0.60–1.40배, 스크린 위 0.36–0.40배다. 보정 전에는 각각 2.5배, 9–25배, 7.8배였다.
- 남은 차이: UE 빔은 고정이라 세 시점이 같다. 웹은 구간마다 빔 색과 각도가 바뀐다. 웹 관객 머리에는 무대 빛 윤곽이 있지만 UE 관객은 거의 검다. 웹의 무대 위 수평 헤이즈 띠가 UE에서는 더 옅다.

## Claude Code에 요청

- 시어터 OP 모드의 맵과 좌석 피커에 `OP 1` 등 문자열 행을 연결하고, `theater-op.ue.json`을 베뉴 선택에 연결한다.
- 시어터 콘서트 리그(백라이트 무빙 8, 측면 붐 10, 윙 4, FOH 14, 추적등 2)를 곡 시점에 맞춰 구동한다. 지금은 재생 상태의 한 순간을 고정 빔으로 배치해서 20·42·52초의 빔이 같다. 웹은 구간마다 색과 각도가 바뀐다.
- 관객 셰이더에 웹의 림·워시(`cu.uRimColor`, `cu.uWash`)를 넣는다. 웹은 재생 중에도 관객 머리 윤곽이 무대 빛으로 보이지만 UE 관객은 거의 검다.
- 조명기 렌즈 인스턴스 `I_Mesh_104`의 인스턴스별 색은 적용하지 않았다.

## 재현

1. 작업 트리에서 `node ../../node_modules/vite/bin/vite.js build --configLoader native`를 실행한다. 이어서 이 폴더의 `export-seats.mjs`, `export-scene.mjs`, `export-crowd.mjs`, `export-rig.mjs`, `export-screens.mjs`를 순서대로 실행한다.
2. `ue5/scripts/venues/TheaterOp/`의 `import_scene.py`, `convert_materials.py`, `fix_collision.py`, `assemble_map.py`, `create_crowd.py`, `create_show.py`, `create_screens.py`를 차례로 UE 커맨드렛(`-run=pythonscript`)에서 실행한다. 장면 메시 수가 바뀌면 먼저 `/Game/Porting/TheaterOp`과 `/Game/Maps/TheaterOp`을 지운다. 재임포트는 사라진 메시를 지우지 않는다.

## 3단계 곡 구동 (2026-11-30)

- 웹의 기구 순서에 맞춰 백라이트 8개, 측면 붐 10개, 윙 4개, FOH 14개, 추적등 2개에 디렉터의 곡 에너지와 팔레트를 적용한다. 백라이트 빔과 그 헤드·요크·렌즈가 같은 방향을 따른다. 나머지 기구는 웹의 고정 조준을 유지한다.
- 정면 스폿 두 개가 팔레트 A·B를 섞고, 무대 워시·백라이트가 팔레트 A·B와 곡 에너지에 맞춰 세트를 비춘다. 앞쪽 스트립은 팔레트 A를 써서 객석등과 함께 페이드된다.
- 렌즈 `I_Mesh_104` 38개는 기구별 색과 밝기를 쓴다. 웹과 같이 같은 곡의 팔레트는 유지되며, 구간에 따른 차이는 에너지와 무빙 각도, 기구별 밝기의 변화로 나타난다.
- 최종 Win64 패키지 `20261130-200524-488-28008`에서 1F 9열 23번의 웹 20·42·52·114초와 UE 20.01·42.00·52.01·114.01초를 비교했다. 보라·주황 백라이트가 무대를 쓸고, 코러스에서 무대 워시가 두드러진다. 같은 시각의 개별 빔 기울기와 폭은 웹과 차이가 있고 UE의 객석 윤곽은 더 어둡다.
- 로그는 `.ue5-local/captures/stage3/TheaterOp/game.log`에 있다. 비교 시트는 같은 폴더의 `pair-web-ue.jpg`와 원본 화면비를 유지한 `pair-full.jpg`다.
