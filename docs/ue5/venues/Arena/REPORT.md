# 아레나 GENERAL UE 이식

## 웹 내보내기

- 웹 `arena` · `general`의 피커 기본 FOH를 기준으로 사용한다.
- 웹 장면에서 일반 메시 140개, 인스턴스 원형 307개와 인스턴스 31,766개를 내보냈다. 5개 좌석 원형의 스탠드 좌석 18,883개가 웹 장면 좌석 배열과 일치한다. 피커 판매 좌석과 필드 의자는 별도로 집계한다.
- 메인 LED 37 × 14.7m와 양쪽 8.4 × 11.2m 두 면을 내보냈다. 메인 화면에만 사각 조명이 있다.

## UE 조립과 검증

- 판매석 14,276석과 148개 피커 블록을 내보냈다. FOH 눈 위치는 `[0, 2.5, 81.4]`m, 카메라 목표는 `[0, 8.3721, 15.2]`m, 수직 FOV는 56°다. 필드 의자 3,740석은 좌판과 프레임으로 구성된다.
- UE가 장면 메시 447개와 텍스처 48개를 임포트했다. 전용 MI 152개를 적용했고 반투명 슬롯 3개를 Nanite에서 제외했다.
- `/Game/Maps/Arena`의 일반 메시 액터 140개와 HISM 307개에 장면 인스턴스 31,766개를 저장했다. 스탠드 좌석 18,883개와 필드 의자 3,740석이 웹과 일치한다.
- 관객 17,445명은 16개 HISM에 배치했다. 웹에 있던 관객 팬라이트 17,445개와 통로 표시점 965개도 배치했다.
- 빔 16개, 스폿 빔 17개, 워시 14개, PAR 11개와 블라인더·스트로브 각 4개를 조립했다. 하우스 스폿 6개, 키 라이트 4개, LED 3면과 중앙 사각 조명 1개를 저장했다.
- 자동화 7/7 Success, 종료 코드 0. 로그는 `.ue5-local/logs/arena-automation.log`다.

## 같은 곡 시점 비교

- 합성 음원 `pop-structure-44k.wav`의 20.07초(verse), 42.81초(pre), 52.01초(chorus)를 패키지와 웹에서 동일하게 확인했다. 패키지 첫 실행은 곡 캡처 전 종료돼 더 길게 다시 실행했다. 웹은 UE가 실제로 저장한 시각으로 다시 그렸다.
- `pair_sheet.py` 결과는 `.ue5-local/captures/arena/pair-foh.jpg`다. 원본은 `.ue5-local/captures/arena/web-matched/`와 `.ue5-local/captures/arena/ue/`에 있다.
- 무대, 중앙 통로, 세 LED 화면과 앨범 아트, 스탠드와 트러스 배치가 대응한다. 프리코러스의 UE 흰 빔은 웹보다 넓고 강하며, 코러스에서 웹의 수평 안개 띠와 UE의 위쪽 팬 조명 방향이 다르다. 객석 팬라이트 색과 화면 제목 줄바꿈에도 차이가 있다.

## 패키지와 QHD GPU

- Win64 Development `20261125-211401-620-31664`, BuildCookRun **204.13초**, 쿡 오류 0개·경고 4개, UAT 종료 코드 0. 패키지에서 `/Game/Maps/Arena`를 열고 음원을 재생했다. 비교 캡처 실행은 닫기 요청 35초 후 캡처 스크립트의 강제 종료 경로로 들어갔다.
- 별도 에디터 `-game` FOH 측정에서 **GPU 11.83ms**, 전체 프레임 34.55ms, VRAM 1.80GB를 기록했다. RTX 2070, 2560×1440 출력, 내부 해상도 75%(1920×1080)다. `.ue5-local/captures/arena/qhd-editor/arena-foh-qhd.png`의 `stat unit` 단일 샘플이다.
- 패키지의 화면 파일은 2560×1440이고 GPU 15.24ms가 표시됐다. 같은 프레임의 `RenderRes` 표시가 1024×768이어서 QHD 수치에는 에디터 측정을 사용했다.

## Claude Code에 요청

- 베뉴 키에 `arena.ue.json`, 판매석 카탈로그 및 블록 지도, FOH 위치를 연결한다.
- 빔의 렌즈·요크·헤드 및 플래시 발광면을 베뉴의 태그나 메타데이터로 찾는다. 현재 런타임은 도쿄 돔 원형 메시 이름과 리그 그룹을 사용한다.

## 재현

1. `npm.cmd run build -- --configLoader native`를 실행한다.
2. 이 폴더의 `export-seats.mjs`, `export-scene.mjs`, `export-crowd.mjs`, `export-rig.mjs`, `export-screens.mjs`를 Node로 실행한다.
3. `ue5/scripts/venues/Arena/`의 `import_scene.py`, `convert_materials.py`, `assemble_map.py`, `create_crowd.py`, `create_show.py`, `create_screens.py`를 차례로 UE 커맨드렛으로 실행한다.
