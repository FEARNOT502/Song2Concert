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

## 아직 하지 않은 것

- QHD GPU 측정, 자동화 7/7.
- 걷기 프로브(보미토리·콘코스): 웹은 카메라가 콘코스 안에 있을 때만 콘코스 조명을 켜는데(`gymnastic-bowl.js` `update`), UE에는 아직 이 동작이 없다.
- 360 모드(`KspoDome360`).

## Claude Code(프레임워크)에 요청

- 베뉴 선택에 `kspo.ue.json`, 카탈로그, 블록 지도, FOH 데크(`fohDeck`)를 연결한다. 현재 디렉터의 FOH 이동은 도쿄 돔 값이다.
- 카메라가 콘코스·보미토리 안에 있을 때 그 구역 조명을 켜는 동작(웹 `inside(f.cam)`).

## 재현

1. `node ../../node_modules/vite/bin/vite.js build --configLoader native`
2. `docs/ue5/venues/KspoDome/`의 `export-seats.mjs`, `export-scene.mjs`, `export-crowd.mjs`, `export-rig.mjs`, `export-screens.mjs`
3. `Build.bat Song2ConcertEditor Win64 Development -Project=<worktree>\ue5\Song2Concert.uproject`(새 워크트리라면)
4. `ue5/scripts/venues/KspoDome/Run-Pipeline.ps1`. 일부만 다시 돌릴 때는 `-From <단계>`. `assemble_map`은 맵을 비우고 다시 만들기 때문에, 그 뒤 단계(관객, 쇼, 스크린)도 함께 다시 돌려야 한다.
5. `ue5/scripts/Package-Win64.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.8'`
