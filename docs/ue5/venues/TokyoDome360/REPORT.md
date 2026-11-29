# 도쿄 돔 360 UE 이식

## 웹 내보내기

- `dome` · `360`의 피커 기본값인 FOH로 들어갔다. 좌석 데이터는 351개 블록과 41,896석이다. 이 수는 웹 피커 카탈로그 기준이며 필드 렌더링의 의자 수와 별개다.
- FOH 눈 위치는 웹 미터 `[0, 2.6, 122]`, 카메라 목표는 `[0, 12.41, 63.35]`, 수직 FOV는 59°다. 360 무대 중심의 z는 63.35m다. UE 맵은 이 값과 16:9의 수평 FOV를 사용한다.
- 장면 메시 470개 중 153개에 기존 돔 에셋을 지정했다. GENERAL 내보내기와 대조한 공유 Venue 메시 152개의 이름과 재질 메타데이터가 일치했다. 나머지 하나는 일반석 GLB 에셋이다. 360 전용 일반 메시 79개와 인스턴스 원형 238개는 새 GLB로 내보냈다.
- 장면 인스턴스 78,552개에 일반석 39,177개, 발코니 1,488개, 박스 벤치·캐비닛 각 18개가 포함된다. 필드 의자 13,566석은 좌판과 프레임 2개씩, 총 27,132 인스턴스다.
- 관객 53,760명(스탠드 40,604명, 필드 13,156명), 관객 팬라이트 53,760개, 통로 표시점 1,082개다. 23 × 10.5m LED 화면은 양면 4조, 총 8면이다. 웹에서 하우스 스폿 9개와 공연 키 라이트 4개의 위치를 읽었다.

## UE 조립과 검증

- Interchange가 360 전용 메시 317개와 텍스처 10개를 임포트했다. 내보낸 메시 이름과 임포트된 이름 집합이 일치했다. 전용 재질 인스턴스 55개를 적용했다.
- 저장한 맵에는 비인스턴스 메시 액터 224개와 HISM 246개, 장면 인스턴스 78,552개가 있다. 좌석 계열 인스턴스는 67,833개로, 필드 의자 두 파트와 박스 가구를 포함한다. UE 관객 53,760명은 16개 HISM이며, 팬라이트와 통로 표시점 합계는 54,842개다. 모두 웹 내보내기 수와 일치한다.
- 공연 리그에 빔 60개, 스폿 빔 32개, 워시 12개, 4F 빔 18개와 블라인더·스트로브 각 4대를 배치했다. 실행 로그에서 네 무빙 헤드 뱅크와 하우스 9개, 키 라이트 4개가 연결됐다. 스크린 태그는 8면에 지정했다. 웹 360 스크린에는 별도 사각 조명이 없다.
- UE 5.8.4 에디터 및 Win64 Development 타깃 빌드가 통과했다. `Automation RunTests Song2Concert`는 **7/7 Success**, 종료 코드 0이다. 자동화 로그 `.ue5-local/logs/dome-360-automation-editor.log`에는 테스트 시작 이전에 `Condition failed` 메시지 15개가 있다. 일곱 테스트의 개별 결과는 모두 Success다.
- 2560×1440 에디터 `-game`, RTX 2070, 내부 해상도 75%(1920×1080)에서 FOH `stat unit` 샘플의 GPU는 **11.71 ms**, VRAM은 1.92GB였다. 같은 샘플의 전체 프레임은 35.81 ms였다. UAT 쿡과 겹친 단일 샘플이다. 원본은 `.ue5-local/captures/dome-360/ue-final/dome-360-foh-final-qhd.png`다.

## 같은 곡 시점 비교

- 합성 음원 `pop-structure-44k.wav`의 웹/UE 곡 시점은 각각 20.00/20.02초(verse), 42.00/42.02초(pre), 52.00/52.05초(chorus)다. 웹은 헤드리스 실시간 렌더링이 세 시점을 건너뛰어, 분석된 곡 맵이 준비되면 자동 렌더링을 멈추고 비트 추적기에 지정 시각을 공급해 그렸다.
- `pair_sheet.py`의 세 장 비교는 `.ue5-local/captures/dome-360/pair-foh.jpg`다. 원본은 같은 폴더의 `web/`, `ue-final/`과 `web-foh-idle.png`다.
- FOH에서 중앙 런웨이, 4개 마스트, 화면의 각도와 앨범 슬리브, 외야 간판, 스탠드와 지붕 윤곽이 대응한다. 벌스의 UE 지붕은 더 어두운 보라색이다. 프리·코러스의 흰 빔과 안개는 UE에서 더 넓게 번지고, 일부 빔 방향과 객석 팬라이트 색이 웹과 다르다. 앞열은 웹의 컷아웃과 UE의 3D 관객 실루엣 차이가 보인다. 마스트 세로 LED 바는 UE에서 하얗게 보인다.

## 패키징

- 첫 실행은 Win64 컴파일과 UBT 뮤텍스가 충돌해 종료됐다. Win64 타깃 빌드가 끝난 뒤 같은 `-WaitForUATMutex` 스크립트를 다시 실행했다.

- Win64 Development 패키지 `20261125-205359-814-29216`의 실행 파일은 `.ue5-local/packages/20261125-205359-814-29216/Windows/Song2Concert.exe`다. BuildCookRun 226.29초, 쿡 오류 0개·경고 4개, UAT 종료 코드 0이다.
- 패키지에서 `/Game/Maps/TokyoDome360`의 로드를 확인했다(10.62초). 같은 RTX 2070, QHD 출력, 75% 내부 해상도의 공연 미리보기 시작 구간에서 `stat unit` GPU **17.06 ms**, VRAM 2.04GB를 기록했다. 시작 직후의 단일 샘플이며 같은 프레임의 전체 시간은 141.40 ms였다. 원본은 `.ue5-local/runs/20261125-205807/printwindow.png`다.
- 초기 리그 생성이 공용 팬라이트 재질을 저장했다. 스크립트의 저장 위치를 360 전용으로 수정하고 공용 파일을 HEAD의 Git LFS 원본으로 복원했다. 최종 리그 조립 뒤 공용 파일의 SHA-256 일치와 보호 경로의 Git diff를 확인했다.

## Claude Code에 요청

- `dome-360.ue.json`, 좌석 및 블록 지도 로드와 맵 선택을 베뉴 키에 연결한다. 현재 런타임은 GENERAL 카탈로그와 FOH 조준점을 사용한다.
- 360 무대의 방위별 무빙 헤드 그룹과 큐 배선을 지원한다. 현행 디렉터는 GENERAL 트러스·딜레이·필드 그룹을 가정한다. 블라인더와 스트로브도 `I_DG1_47`, `I_DG1_49` 대신 360의 면 컴포넌트를 태그로 찾도록 한다.
- FOH 모니터를 베뉴별 메타데이터로 연결한다. UE 로그는 360 맵에서 쇼·룸·큐 화면을 찾았지만, 웹과 모니터별 콘텐츠를 비교하지는 못했다.

## 재현

1. 저장소 루트에서 `npm.cmd run build -- --configLoader native`를 실행한다.
2. 이 폴더의 `export-seats.mjs`, `export-scene.mjs`, `export-crowd.mjs`, `export-rig.mjs`, `export-screens.mjs`를 Node로 실행한다. 웹 중간 산출물은 `.ue5-local/export/dome-360/` 아래에 생성된다.
3. `ue5/scripts/venues/TokyoDome360/`의 `import_scene.py`, `convert_materials.py`, `assemble_map.py`, `create_crowd.py`, `create_show.py`, `create_screens.py`를 차례로 `UnrealEditor-Cmd.exe <project> -run=pythonscript -script=<script> -unattended -nop4 -nosplash`로 실행한다.
4. `Package-Win64.ps1`로 Development 패키지를 만들고 `/Game/Maps/TokyoDome360`을 인자로 실행한다. 웹 캡처는 이 폴더의 `capture-web-show.mjs`, UE 캡처는 `-S2CPlay`, `-S2CShotAt=20,42,52`, `-S2CShotDir`로 생성해 `pair_sheet.py`로 대조한다.
