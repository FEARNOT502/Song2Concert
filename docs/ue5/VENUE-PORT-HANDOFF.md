# 나머지 베뉴 UE 이식: Codex · Antigravity 핸드오프

2026-11-25 · Claude Code가 작성했다. 아래 프롬프트 두 개를 각 도구에 그대로 붙여 넣는다.

## 순서와 분담

이식 순서는 **돔 360 → 스타디움 → 아레나 → KSPO → 시어터 → 클럽**이다. 콘서트홀은 이식하지 않는다(2026-11-26 사용자 결정, UE 베뉴 선택창에서도 뺐다). 두 도구가 앞에서부터 나눠 맡는다. 한 베뉴를 끝낸 도구는 아래 표에서 아직 아무도 잡지 않은 다음 베뉴를 맡는다.

| 순서 | 베뉴 | 웹 id · 모드 | 처음 맡는 도구 | 웹 원본(읽기 전용) |
| --- | --- | --- | --- | --- |
| 1 | 돔 360 | `dome` · `360` | **Codex** | `src/three/venues/dome*.js`, `td-*.js` (360 무대·객석 배치) |
| 2 | 스타디움 | `stadium` · general(다음에 360) | **Antigravity** | `stadium.js`, `ssa-*.js` |
| 3 | 아레나 | `arena` · general(다음에 360) | 먼저 끝낸 쪽 | `arena*.js` |
| 4 | KSPO DOME | `gymnastic-arena` · general(다음에 360) | 다음 | `gymnastic-*.js`, `src/three/gymnastic-arena-plan.js` |
| 5 | 시어터 | `theater` · general(다음에 op) | 다음 | `theater-*.js`, `orchestra.js` |
| 6 | 클럽 | `club` | 다음 | `club*.js` |
| 7 | 콘서트홀 | `concerthall` | **이식 안 함** | — |

진행 상황은 이 문서의 **진행 표**(맨 아래)에 각 도구가 직접 적는다. 한 줄에 베뉴, 담당, 상태, 마지막 패키지와 캡처 경로를 쓴다. 이 표가 담당이 겹치지 않게 하는 유일한 장치다.

## 지금까지의 도쿄 돔 GENERAL 이식(따라 할 기준)

자세한 기록은 `docs/ue5/HANDOFF.md`의 "도쿄 돔 일반석 배치", "도쿄 돔 전체 장면 이식", "관객·지붕·조명·음원 재생" 절에 있다. 웹 장면 코드를 UE로 다시 짜지 않았다. 웹 앱이 기준 좌석에서 실제로 렌더하는 장면을 내보내 UE에서 다시 조립했다.

| 단계 | 돔에서 쓴 것 | 결과 |
| --- | --- | --- |
| 웹 진입 | `docs/ue5/web-dome-session.mjs`(`openDome`) | `dist`를 로컬로 띄우고 `?debug`에서 베뉴, 모드, 좌석을 고른 뒤 ENTER |
| 장면 내보내기 | `docs/ue5/export-dome-venue.mjs` | `structure.glb`(월드 좌표로 구운 일반 메시), `instanced.glb`(인스턴스 원형), `venue.json`(인스턴스 변환, 재질 선형값, 스포트라이트) |
| 좌석 | `export-dome-seats.mjs` → `create_dome_general_seats.py` | 좌석 인스턴스 행렬을 HISM으로 배치. 웹 수와 같지 않으면 실패한다 |
| 임포트 | `import_dome_venue.py` | Interchange. 메시는 Nanite |
| 재질 | `convert_dome_materials.py` | 프로젝트 마스터 `M_S2C_Lit/Translucent/Unlit`의 MI. 웹의 선형값과 HDR 발광을 쓰고, 텍스처는 Interchange에서 가져온다 |
| 맵 | `create_dome_venue_map.py` | `/Game/Maps/TokyoDomeGeneral`. 구조물, HISM, 하우스 스폿, 기준 좌석 카메라 |
| 관객 | `export-dome-crowd.mjs` → `create_dome_crowd.py` | 3D 사람 12종 ISM, custom data 7개 |
| 공연 리그 | `create_dome_show.py`(`export_dome_fanlights.py` 포함) | 빔 원뿔 ISM, 무버, 블라인더·스트로브(`S2C.Flash`), 응원봉 ISM(`S2C.Sticks`), 헤이즈, PPV, `AS2CShowDirector` |
| 스크린 | `export-screen-art.mjs` → `create_dome_screens.py` | LED 재질과 태그 `S2C.Screen`, `aspect=<w/h>` |
| 지붕 등 특수 재질 | `create_dome_roof.py` | 웹 셰이더를 UE 재질로 옮겼다 |
| 시각 보정 | `fix_dome_visuals.py` | 무대 막, LED 바, 장비 재질의 지직거림 처방 |
| 걷기용 충돌 | `fix_dome_collision.py`(임포트 직후) | Nanite 메시의 충돌은 대체(fallback) 메시로 만들어지는데, 임포트 기본값(대체 목표 `Auto`)은 이를 크게 단순화해(돔 24 m 콘코스 바닥 22372 → 1217 삼각형) 바닥에 구멍과 요철이 생긴다(돔 4층 보미토리 뒤 콘코스). `fallback_target`을 `PERCENT_TRIANGLES`, 비율 1.0으로 둔다. `Auto`인 채로 비율·오차만 바꾸면 무시된다. 구조물만(걷기는 인스턴스 메시를 무시) |

변환 규칙은 다음과 같다. 위치는 웹 `(x, y, z)` m → UE `(x, z, y)`×100 cm다. 쿼터니언은 `(x, y, z, w)` → `(−x, −z, −y, w)`, 스케일은 `(sx, sy, sz)` → `(sx, sz, sy)`다. 스포트라이트는 칸델라를 그대로 쓴다. 색은 선형값에서 sRGB로 바꾼다.

## 베뉴 하나의 완료 기준

1. **맵** `/Game/Maps/<Map>`: 이름 규칙은 `Stadium`, `Stadium360`, `Arena`, `Arena360`, `KspoDome`, `KspoDome360`, `Theater`, `TheaterOp`, `Club`, `ConcertHall`이고, 돔 360은 `TokyoDome360`이다. 콘텐츠는 `/Game/Porting/<Map>/**`에만 둔다. 돔 360은 `/Game/Porting/TokyoDome/Venue/**` 구조물을 **읽기만** 하고 다시 쓰고, 360 전용으로 바뀌는 것(무대, 필드 좌석, 관객, 리그)만 `/Game/Porting/TokyoDome360/**`에 둔다.
2. 웹 기준 좌석의 카메라(웹 피커 기본 좌석. 좌석이 없는 클럽·콘서트홀은 웹 베뉴의 `camera.pos/target`)와 같은 화각에서 구조물, 좌석, 관객, 무대, 스크린, 공연 리그, 응원봉이 웹과 나란히 맞는다.
3. 태그는 돔과 같은 계약을 따른다: `S2C.Screen`(+`aspect=`), `S2C.Sticks`, `S2C.Flash`(ISM 태그 `blinder`/`strobe`/`flare`), `S2C.Fog`, `S2C.LocalHaze`, `S2C.PPV`, `S2C.KeyLight`, `S2C.MoverLight`, `S2C.ScreenLight`, `S2C.Director`. 같은 이름이면 디렉터가 그대로 구동한다.
4. **데이터**(`ue5/Content/NonAssets/Venues/`): `<key>-seats.json`(돔 `dome-general-seats.json`과 같은 형식: blocks, seats{block:{row:[[num,x,y,z,yaw,standing]]}}, defaultSeat, eye, stageTarget)와 `<key>-block-map.json`(돔 `dome-block-map.json`과 같은 형식, 피커 지도가 있는 베뉴만)이다. `<key>.ue.json`에는 `{ "map": "/Game/Maps/<Map>", "fohEye": [x,y,z], "stageTarget": [x,y,z], "defaultSeat": {...} | null, "camera": {...} }`를 웹 미터로 쓴다. `<key>`는 `stadium`, `stadium-360`처럼 쓴다. 이 데이터는 웹 원본에서 내보내는 스크립트로 만들고 손으로 쓰지 않는다.
5. **걷기 충돌**: 임포트한 구조물 메시의 Nanite 대체 메시를 원본으로 둔다(`fix_dome_collision.py` 방식). 기준 좌석에서 WASD로 주요 동선(보미토리 → 콘코스, 플로어, 무대 앞)을 걸어 막히거나 튀는 곳이 없는지 본다.
6. **검증**: 에디터 `-game` 또는 패키지 캡처를 웹 같은 좌석·같은 곡 시점과 나란히 비교한다(`pair_sheet.py`). 기준 좌석 QHD GPU 프레임타임과 자동화 7/7 결과를 진행 표와 보고에 남긴다.

## 공통 규칙

- **작업 폴더는 도구마다 따로 쓴다.** Codex는 `.worktrees/ue5-venues-codex`(브랜치 `codex/ue5-venues`), Antigravity는 `.worktrees/ue5-venues-ag`(브랜치 `antigravity/ue5-venues`)이다. 두 브랜치 모두 Claude Code가 이 문서와 함께 만든 커밋에서 시작한다.
- 테스트 음원과 기존 캡처는 절대 경로로 쓴다: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\.ue5-local\test-audio\`.
- **스크립트는 베뉴별로 새로 만든다.** 위치는 `ue5/scripts/venues/<map>/*.py`, `docs/ue5/venues/<map>/*.mjs`다. 돔 스크립트는 복사해서 고치되 원본은 고치지 않는다. 웹 진입 공통 모듈이 필요하면 `docs/ue5/venues/web-venue-session.mjs`를 새로 만든다. 먼저 만든 도구가 만들고, 다른 도구는 그것을 쓰기만 한다(고칠 일이 생기면 진행 표에 적는다).
- **수정 금지**: `src/`, `public/`(웹), `ue5/Source/**` 전체(C++: 디렉터, HUD, 베뉴, 오디오, 걷기는 Claude Code가 고친다), `.uproject`, `Song2Concert.Build.cs`, `/Game/Porting/TokyoDome/**`와 `/Game/Maps/TokyoDomeGeneral`, `/Game/Porting/Materials/M_S2C_*`(공용 마스터·쇼 재질은 읽기만 하고, 베뉴 전용 변형은 `/Game/Porting/<Map>/Materials/`에 만든다), `DefaultEngine.ini`의 `GameDefaultMap`.
- **허용되는 설정 변경**: `ue5/Config/DefaultGame.ini`에 `+MapsToCook=(FilePath="/Game/Maps/<Map>")` 한 줄만 더할 수 있다. 패키지에서 `Song2Concert.exe /Game/Maps/<Map> -windowed ...`로 그 맵을 연다.
- **Live Coding은 끈다.** 에디터(`-game` 포함)에서 Live Coding이 켜져 있으면 같은 프로젝트의 다른 작업 폴더가 모두 빌드하지 못한다("Unable to build while Live Coding is active"). 자기 작업 폴더에 `ue5/Config/DefaultEditorPerProjectUserSettings.ini`를 만들고 `[/Script/LiveCoding.LiveCodingSettings]`, `bEnabled=False` 두 줄을 넣는다. 확인이 끝난 에디터 `-game` 창은 바로 닫는다.
- **패키징은 머신당 하나다**(UAT 뮤텍스). `ue5/scripts/Package-Win64.ps1`은 `-WaitForUATMutex`로 기다린다. 에디터 GUI는 띄우지 않는다(커맨드렛, `-game`, 패키지만).
- C++ 동작이 더 필요하면(예: 베뉴마다 다른 FOH 위치, 다른 태그) 직접 고치지 말고 진행 표와 보고의 "Claude Code에 요청" 칸에 적는다. Claude Code가 베뉴 프레임워크(베뉴 선택 시 맵 로드, `<key>.ue.json`/좌석·지도 데이터 읽기, 베뉴별 FOH·팬라이트 맵·모니터)를 맡아 두 브랜치를 합친다.
- git commit은 자기 브랜치에만 한다. push와 main 병합은 하지 않는다. 개인 음원은 쓰지 않는다.
- 사용자는 실제 사진, 좌석 배치도, 웹과 나란히 보고 판단한다. "됐다"고 쓰기 전에 같은 시점의 전/후 캡처를 직접 열어 본다.

## 프롬프트 — Codex

```text
작업 폴더: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-venues-codex (브랜치 codex/ue5-venues, 이미 체크아웃됨)
Unreal Engine 5.8.4 프로젝트 ue5/Song2Concert.uproject 에 웹 앱의 다른 베뉴를 도쿄 돔 GENERAL과 같은 방식으로 옮깁니다.
먼저 읽을 것: docs/ue5/VENUE-PORT-HANDOFF.md(순서, 분담, 완료 기준, 공통 규칙, 진행 표), docs/ue5/HANDOFF.md의 "도쿄 돔 일반석 배치"·"도쿄 돔
전체 장면 이식"·"관객·지붕·조명·음원 재생" 절, ue5/scripts 의 create_dome_*.py·import_dome_venue.py·convert_dome_materials.py,
docs/ue5/export-dome-*.mjs·web-dome-session.mjs.

당신의 첫 베뉴: 돔 360 (웹 dome, 모드 360). 맵 /Game/Maps/TokyoDome360, 전용 콘텐츠 /Game/Porting/TokyoDome360/**.
구조물(/Game/Porting/TokyoDome/Venue/**)은 읽기만 하고 재사용합니다. 360에서 달라지는 무대 위치, 필드 좌석, 관객, 리그, 스크린, 기준 좌석과
카메라는 웹 360 모드에서 다시 내보냅니다. 끝나면 진행 표에서 아무도 잡지 않은 다음 베뉴(아레나 → 시어터 …)를 이어서 맡습니다.

할 일(베뉴마다)
1) docs/ue5/venues/<map>/ 에 웹 진입·장면·좌석·관객·스크린 내보내기 스크립트(돔 스크립트를 복사해 베뉴/모드로 고침)
2) ue5/scripts/venues/<map>/ 에 임포트·재질 변환·맵 조립·좌석·관객·공연 리그·스크린 커맨드렛 스크립트
3) ue5/Content/NonAssets/Venues/<key>-seats.json, <key>-block-map.json(피커 지도가 있으면), <key>.ue.json 을 웹 원본에서 내보냄
4) DefaultGame.ini 에 +MapsToCook 한 줄, 패키지(-WaitForUATMutex), 웹과 같은 좌석·같은 곡 시점 비교(pair_sheet.py), QHD GPU, 자동화 7/7
5) 진행 표 갱신, 자기 브랜치에 커밋

수정 금지와 규칙은 핸드오프 "공통 규칙" 그대로입니다(ue5/Source, 웹 src·public, 돔 콘텐츠·맵, 공용 M_S2C_* 재질, .uproject, Build.cs 금지,
GUI 금지, push·main 병합 금지). C++ 가 필요하면 진행 표 "Claude Code에 요청" 칸에 적습니다.

결과 보고(채팅 + docs/ue5/venues/<map>/REPORT.md)
1) 단계별로 한 일과 수치(메시, 인스턴스, 좌석 수가 웹과 같은지), 2) 웹·UE 나란히 캡처 경로와 맞은 점·남은 차이,
3) 패키지 이름·QHD GPU·자동화 결과, 4) Claude Code에 요청할 C++/프레임워크 항목, 5) 못 한 것
```

## 프롬프트 — Antigravity

```text
작업 폴더: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-venues-ag (브랜치 antigravity/ue5-venues, 이미 체크아웃됨)
Unreal Engine 5.8.4 프로젝트 ue5/Song2Concert.uproject 에 웹 앱의 다른 베뉴를 도쿄 돔 GENERAL과 같은 방식으로 옮깁니다.
먼저 읽을 것: docs/ue5/VENUE-PORT-HANDOFF.md(순서, 분담, 완료 기준, 공통 규칙, 진행 표), docs/ue5/HANDOFF.md의 "도쿄 돔 일반석 배치"·"도쿄 돔
전체 장면 이식"·"관객·지붕·조명·음원 재생" 절, docs/ue5/VISUALS-ANTIGRAVITY.md(지난번 당신의 시각 보정), ue5/scripts 의 create_dome_*.py·
import_dome_venue.py·convert_dome_materials.py·fix_dome_visuals.py, docs/ue5/export-dome-*.mjs·web-dome-session.mjs.

당신의 첫 베뉴: 스타디움 (웹 stadium, 모드 general; 끝나면 360). 맵 /Game/Maps/Stadium(·Stadium360), 콘텐츠 /Game/Porting/Stadium/**.
웹 원본: src/three/venues/stadium.js, ssa-*.js, 공용 src/three/stands.js·concert-production.js(읽기 전용). 기준 좌석은 웹 피커의 스타디움 기본 좌석.
끝나면 진행 표에서 아무도 잡지 않은 다음 베뉴(KSPO → 클럽 …)를 이어서 맡습니다.

할 일(베뉴마다)
1) docs/ue5/venues/<map>/ 에 웹 진입·장면·좌석·관객·스크린 내보내기 스크립트(돔 스크립트를 복사해 베뉴/모드로 고침). 웹 진입 공통 모듈이
   필요하면 docs/ue5/venues/web-venue-session.mjs 를 만들되, 이미 있으면 그대로 씁니다
2) ue5/scripts/venues/<map>/ 에 임포트·재질 변환·맵 조립·좌석·관객·공연 리그·스크린·시각 보정 커맨드렛 스크립트
3) ue5/Content/NonAssets/Venues/<key>-seats.json, <key>-block-map.json(피커 지도가 있으면), <key>.ue.json 을 웹 원본에서 내보냄
4) DefaultGame.ini 에 +MapsToCook 한 줄, 패키지(-WaitForUATMutex), 웹과 같은 좌석·같은 곡 시점 비교(pair_sheet.py), 지직거림 temporal_noise,
   QHD GPU, 자동화 7/7
5) 진행 표 갱신, 자기 브랜치에 커밋

수정 금지와 규칙은 핸드오프 "공통 규칙" 그대로입니다(ue5/Source, 웹 src·public, 돔 콘텐츠·맵, 공용 M_S2C_* 재질, .uproject, Build.cs 금지,
GUI 금지, push·main 병합 금지). C++ 가 필요하면 진행 표 "Claude Code에 요청" 칸에 적습니다.

결과 보고(채팅 + docs/ue5/venues/<map>/REPORT.md)
1) 단계별로 한 일과 수치(메시, 인스턴스, 좌석 수가 웹과 같은지), 2) 웹·UE 나란히 캡처 경로와 맞은 점·남은 차이,
3) 패키지 이름·QHD GPU·자동화 결과, 4) Claude Code에 요청할 C++/프레임워크 항목, 5) 못 한 것
```

## 진행 표

| 베뉴 | 담당 | 상태 | 마지막 패키지 · 캡처 | Claude Code에 요청 |
| --- | --- | --- | --- | --- |
| 돔 360 | Codex | 완료(커밋 `749c93b`, `codex/ue5-venues`). 자동화 7/7, QHD GPU 11.71ms(에디터) / 17.06ms(패키지 시작 구간) | `20261125-205359-814-29216` · `.ue5-local/captures/dome-360/pair-foh.jpg` | 360 카탈로그·FOH, 방위별 리그 큐, 플래시 발광면, FOH 모니터 |
| 스타디움 | Antigravity | GENERAL·360 완료(커밋 `68e4bad`·`95140ee`, `antigravity/ue5-venues`) | general `20261125-213921-648-29572` · [pair-stadium-general.jpg](../../.ue5-local/captures/stadium/pair-stadium-general.jpg) (QHD GPU 13.57ms/15.64ms, noise 0.0004) · 360 `20261125-230303-405-34956` · [pair-stadium-360.jpg](../../.ue5-local/captures/stadium360/pair-stadium-360.jpg) (QHD GPU 14.50ms/17.31ms, noise 0.0019, 자동화 7/7) | `<key>.ue.json` 로드(카탈로그·fohEye·stageTarget·haze·beamGain·round/turn), Stadium room/IR, 일반화된 조명·플래시 바인딩(`I_Mesh_225..228`/`I_SG2_51·53`/`I_SR3_69·71`/`I_Concert_equipment_2`) 및 `house` 디밍, 공용 `M_S2C_LedStrip` SM6 컴파일 오류 수정 |
| 아레나 | Codex | GENERAL·360 완료(커밋 `124a93a`·`e9b421f`). 자동화 각각 7/7, QHD GPU 11.83 / 12.69ms | `20261125-211401-620-31664` · `.ue5-local/captures/arena/pair-foh.jpg` / `20261125-213955-247-35116` · `.ue5-local/captures/arena-360/pair-foh.jpg` | 카탈로그·FOH, 베뉴별 리그와 플래시 발광면 |
| KSPO DOME | Claude Code · Codex | GENERAL·360 패키지 완료(`claude/ue5-kspo`). 자동화 7/7. QHD 재생 GPU 중앙값 GENERAL 11.63 ms, 360 11.12 ms. 360 스탠드 직광 보정 및 FOH 구도 확인. 웹과 빔·헤이즈 차이는 남음 | `20261129-213322-695-13724` · `.ue5-local/captures/kspo/pair-foh-roofdark.jpg`, `.ue5-local/captures/kspo-360/pair-foh-recheck-full.jpg` | `kspo*.ue.json`·카탈로그·FOH 연결, 360 빔 경계와 사방 큐, 플래시 발광면·무버 외형·FOH 모니터, 콘코스 안에서만 콘코스 조명 |
| 시어터 | Codex → Claude Code(서브에이전트) | OPEN PIT·OP SEATING 패키지 완료(한 패키지에 두 맵). 자동화 7/7(에디터). QHD GPU 10.01 / 10.30ms(내부 75%). 걷기 충돌 폴백 수정, 노출 보정(PPV bias −2.0)으로 빔·장면 밝기를 웹에 맞춤, OP 콘서트 무대의 비계 타워·계단 제거(웹·UE) | `20261126-014846-791-35356` · `.ue5-local/captures/theater/pair-final.jpg` / `.ue5-local/captures/theater-op/pair-final.jpg` | 시어터 피커 지도·행 이름(`OP 1` 등)과 `theater*.ue.json`을 베뉴 선택에 연결, 시어터 리그(뮤지컬 추적등·콘서트 백라이트·붐·FOH)를 곡 시점으로 구동(지금은 재생 한 순간 고정), 관객 림·워시, 선반·무대 세트 구간별 색 |
| 클럽 | Antigravity | 완료(커밋 `613f446`) | `20261126-003029-334-30468` · [pair-club.jpg](../../.ue5-local/captures/club/pair-club.jpg) (QHD GPU 9.97ms/10.29ms, noise 0.0005, 자동화 7/7) · [REPORT](venues/club/REPORT.md) | `S2CShowFixtures.cpp:61` `Z<450` `bFloor` 판정 개선(클럽 천장 조명 오판 해소), `blinders` face(`I_DG1_47`)·헤드 하드코딩 제거 및 플레어 지원, `club.ue.json` 로드·Club IR |
| 콘서트홀 | — | 이식 안 함(사용자 결정). UE 베뉴 선택창에서 제외(`venues.json`, `export-venue-ui-data.mjs`) | | |
