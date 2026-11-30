# 아레나 360 UE 이식

## 웹 내보내기

웹 `arena` · `360`의 기본 FOH에서 실제 장면을 읽는다. 피커의 플로어 설명은 스탠딩으로 표시되지만, 현행 웹 장면은 필드 의자 메시를 생성한다. 좌석 배치는 렌더된 의자를 기준으로 집계한다.

## UE 조립과 검증

- 웹 판매석 18,883석과 208개 블록, 기준 카메라는 `arena-360-seats.json`, `arena-360-block-map.json`, `arena-360.ue.json`에 생성했다. FOH 눈 위치는 `[0, 2.5, 81.4]`m, 목표는 `[0, 8.76, 45]`m, 수직 FOV는 56°다.
- 내보낸 메시 446개 중 100개는 GENERAL 에셋을 참조한다. 전용 메시 346개(비인스턴스 57, 원형 289)와 텍스처 12개를 임포트했다. 전용 MI 77개를 적용했다.
- 맵에 일반 메시 액터 152개, HISM 294개, 장면 인스턴스 33,436개를 저장했다. 스탠드 좌석 18,883개와 필드 의자 4,485석(두 파트)은 웹과 일치한다.
- 관객 22,653명, 관객 팬라이트 22,653개, 통로 표시점 965개, LED 6면을 배치했다. 빔 34개, 스폿 빔 16개, 워시 4개, 블라인더와 스트로브 각 4개, 하우스 6개와 키 라이트 4개를 저장했다.
- 자동화 7/7 Success, 종료 코드 0. 로그는 `.ue5-local/logs/arena-360-automation.log`다.

## 같은 곡 시점 비교

- 합성 음원 `pop-structure-44k.wav`의 20.50초(verse), 42.00초(pre), 52.01초(chorus)를 패키지와 웹에서 동일하게 확인했다. 웹은 UE가 실제로 저장한 시각에서 다시 그렸다.
- `pair_sheet.py` 결과는 `.ue5-local/captures/arena-360/pair-foh.jpg`다. 원본은 같은 폴더의 `web-matched/`와 `ue/`다.
- 중앙 무대와 계단, 화면과 앨범 아트, 관객석 층과 좌석 배치는 대응한다. UE 프리코러스에서는 웹보다 좌측 빔이 강하고 뒤쪽 객석에 앰버색이 더 번진다. 코러스의 빔 방향, 객석 팬라이트 색과 밝기, 앞열 3D 관객 실루엣에도 차이가 있다.

## 패키지와 QHD GPU

- Win64 Development `20261125-213955-247-35116`, BuildCookRun **199.76초**, 쿡 오류 0개·경고 4개, UAT 종료 코드 0이다. 첫 실행은 쿡 뒤 IoStore가 Zen 프로젝트를 찾지 못해 종료됐다. 에디터 게임이 종료된 상태에서 같은 UAT 뮤텍스 절차를 다시 실행했다.
- 패키지에서 `/Game/Maps/Arena360` 로드, 합성 음원 재생과 세 캡처를 확인했다. 게임과 부트스트랩 종료 코드는 모두 0이다. 실행 중 오디오 버퍼 언더런 로그가 있었다.
- RTX 2070의 에디터 `-game` FOH 샘플은 **GPU 12.69ms**, 전체 프레임 19.86ms, VRAM 1.83GB다. QHD 출력 2560×1440, 내부 75%(1920×1080), 원본 `.ue5-local/captures/arena-360/qhd-editor/arena-360-foh-qhd.png`다.
- 패키지 게임의 QHD 화면에서는 GPU 13.78ms가 표시됐다. 해당 샘플의 `RenderRes` 표시가 1024×768이어서 QHD 수치에는 에디터 측정을 사용했다.

## Claude Code에 요청

- `arena-360` 키와 맵, 판매석 카탈로그, FOH 조준점 및 모니터를 베뉴 프레임워크에 연결한다.
- 렌즈·요크·헤드와 플래시 발광면을 원형 에셋 이름 대신 태그나 베뉴별 메타데이터로 찾아 360 큐를 구동한다.

## 3단계 보정 (관객 림·워시, 360 빔·밝기)

- **관객 림·워시(`a6f31e45`)**: `/Game/Porting/Show/MPC_S2CShow`의 `CrowdRim`, `CrowdRimColor`, `CrowdWash`, `CrowdAmb`, `CrowdStage`와 `/Game/Porting/Materials/M_S2C_Person`(`CrowdRimWash`)을 통해 플로어 및 1~3층 관객 실루엣에 웹과 동일한 림·워시·블라인더 반응이 적용된다.
- **아레나 360 빔 교차·밝기(`966e9758`)**:
  - `S2CShowDirector::HandleSongLoaded`의 `"your file"` 폴백 및 `ConfigureRoundCues`의 월드 공간 상부 조준 유지(`SectorCue.Reset()`), `bFloor` 회전 제외, `bDelay`(`Lift = 1.0f, BeamGain = 0.58f`), `Wash`(`BeamGain = 0.0f`)를 적용해 코러스 52초 좌우 빔 교차를 웹과 맞췄다.
  - `ue5/scripts/venues/Arena360/create_show.py`에서 전용 `/Game/Porting/Arena360/Materials/MI_S2C_Beam`(`BeamIntensity = 0.85`), `Flash_*` `Softness = 0.78`, `FLASH` 루프 내 물리 `SpotLight` 스폰 제거, `Show_PostProcess` 수동 노출(`auto_exposure_bias = 0.22`)을 적용해 기존 42초 프리코러스 하얀 웨지 과노출을 제거했다.
- **검증 및 남은 차이**:
  - Win64 패키지(`20261130-204351-860-30800`) 비교 시트 `.ue5-local/captures/stage3-final/Arena360/pair-full.jpg`에서 42초 스탠드 노출 안정화, 52초 빔 교차 및 관객 림·워시를 확인했다.
  - 웹 캡처 스크립트가 `20s -> 42s`를 건너뛰어 웹 42초 프레임에서는 `spot` 빔이 회전 중간 각도에 걸리지만 연속 재생되는 UE에서는 하우스 방향으로 펼쳐지며, 웹 `show.js:282`의 `60 / bps` 조건 차이로 42초 무버 점등 상태가 다르다.

## 재현

1. GENERAL의 `docs/ue5/venues/Arena/export-scene.mjs`로 기준 장면을 내보내고 GENERAL 에셋을 임포트한다.
2. 이 폴더에서 `export-seats.mjs`, `export-scene.mjs`, `export-crowd.mjs`, `export-rig.mjs`, `export-screens.mjs`를 실행한다. GENERAL과 메타데이터가 일치하는 구조 및 좌석 원형은 기존 경로를 참조한다. 각 인스턴스 변환은 360 장면에서 읽는다.
3. `ue5/scripts/venues/Arena360/`의 임포트, 재질, 맵, 관객, 쇼, 스크린 스크립트를 순서대로 UE 커맨드렛으로 실행한다.
