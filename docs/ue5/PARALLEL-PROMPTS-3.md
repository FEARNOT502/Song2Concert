# UE5 3차 병렬 작업: Claude Code · Antigravity

2026-11-24 · Claude Code 작성. 기준 커밋 `a7cb609`. 아래 "프롬프트" 블록을 Antigravity에 그대로 붙여 넣으면 된다.

## 분담

같은 폴더에서 두 도구가 동시에 빌드·쿡하면 Intermediate와 Saved/Cooked가 서로 깨진다. 그래서 작업 폴더를 나눴다.

| 누가 | 작업 폴더 · 브랜치 | 하는 일 | 고쳐도 되는 파일 |
| --- | --- | --- | --- |
| **Claude Code** | `.worktrees/ue5-first-session` · `codex/ue5-first-session` | 1 WASD+Shift 이동, 마우스 시점 / 2 실행 순서 앨범아트 / 3 곡 로딩 UI / 5 백그라운드 재생 / 8b FOH 좌석 / HIT 키 `=` | `Private/App/**`, `Public/App/**`, 새 파일 `Show/S2CWalk.*`, `S2CShowDirector`의 `HandleKeys`·`MoveToSeat`·`BeginPlay` 일부 |
| **Antigravity** | `.worktrees/ue5-visuals` · `antigravity/ue5-visuals` | 4 돌출무대 조명 범위 / 6 스트로브·블라인더 터짐 / 7 스크린 뒤 타프·무대 LED 바 지직거림 / 8a 스크린 해상도 | 아래 프롬프트의 "고쳐도 되는 곳" |

두 브랜치는 Claude Code가 합친다. `.uasset`/`.umap`은 Antigravity만 바꾼다(바이너리는 병합이 안 된다).

## 프롬프트 (Antigravity에 붙여 넣기)

```text
작업 폴더: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-visuals  (브랜치 antigravity/ue5-visuals, 이미 체크아웃됨)
Unreal Engine 5.8.4 C++ 프로젝트 ue5/Song2Concert.uproject (도쿄 돔 GENERAL 공연 장면)의 공연 시각 품질 네 가지를 고치세요.
사용자는 실제 사진·웹 버전과 나란히 놓고 판단합니다. "고쳤다"고 하려면 같은 시점의 전/후 캡처를 반드시 직접 보고 비교하세요.

먼저 읽을 것
- docs/ue5/HANDOFF.md (특히 "커밋, 지직거림, 동기 실측, 스트로브·블라인더, 연출 대조" 절: temporal_noise.py, -S2CFreezeAt,
  r.ScreenPercentage=75 결정 근거, 스트로브·블라인더 이식 내용)
- ue5/scripts/create_dome_show.py (장비·빔·블라인더·스트로브를 에디터 파이썬으로 레벨에 배치), Show/S2CWebRig.*, Show/S2CShowDirector.cpp
  (DriveBeams·Flash 구동·UpdateScreens), Show/S2CScreenArt.* (스크린 렌더 타깃), 재질 M_S2C_LedScreen / M_S2C_FlashFace / M_S2C_Beam
- 웹 원본(읽기 전용): src/three/rig.js, src/three/show.js(runBlinders, runStrobes, flashUnits), src/three/stage.js, src/three/core.js(screenContent)

고칠 것
4) 돌출무대(무대에서 객석 쪽으로 뻗은 런웨이) 조명의 범위가 너무 넓어 플로어 관객까지 빛 안에 들어간다. 런웨이 위만 비추도록 원뿔 각도/조준/감쇠를
   줄인다. 웹 rig.js의 해당 장비 각도와 비교하고, 바꾼 값과 근거를 보고한다.
6) LED 스트로브·블라인더가 켜질 때 플로어는 밝아지지만 "무대에서 팍 터지는" 느낌이 없다. 코러스 진입(아래 테스트 곡 44.93 s)과 HIT(재생 중 = 키)에서
   발광면 자체가 눈부시게 하얗게 터지고(블룸 포함) 짧은 빔이 보이도록 한다. 웹의 같은 시점(capture-web-show.mjs)과 나란히 비교한다.
   (Claude Code 확인: GLB 본체는 레벨에 있다. TokyoDome_Instanced 의 I_strobe_1–7 ×4, 발광면 I_DG1_49 ×4, I_blinder8_1–8 ×4,
   발광면 I_DG1_47 ×4, 앞 트러스 높이 약 27 m, x ±10.5/±31.6 m, 웹 concert-production.js flashUnits 위치와 같음.
   그러니 모델 누락이 아니라 발광면 세기·블룸·빔 표현 문제다.)
7) 재생 중 (a) 스크린 뒤 타프(무대 뒤 막)와 (b) 무대의 LED 바가 지직거린다(TSR 지터에 얇고 밝은 면이 흔들림).
   -S2CFreezeAt 로 멈춘 장면을 연속 캡처해 temporal_noise.py 로 전/후 수치를 잰다. 원인별 처방 예: 얇은 발광 지오메트리의 굵기·밉/필터,
   재질의 스펙큘러·러프니스, 발광체 Responsive AA/속도 출력, TSR 설정. 전체 화면 해상도를 더 올리는 처방은 GPU 비용(QHD 기준)과 함께 보고만 하고
   적용하지 않는다.
8a) 스크린(LED 월) 해상도가 낮아 보인다. MakeScreenTarget(현재 폭 2048), 밉·필터, M_S2C_LedScreen 의 LED 픽셀 표현을 점검해 A25 6열 4번 좌석에서
   또렷하게 보이게 한다. 렌더 타깃 크기를 올리면 GPU·메모리 비용을 보고한다.

고쳐도 되는 곳
- ue5/scripts/create_dome_show.py, ue5/scripts 의 새 스크립트
- ue5/Source/Song2Concert/Private/Show/S2CWebRig.cpp, Public/Show/S2CWebRig.h, Private/Show/S2CScreenArt.cpp, Public/Show/S2CScreenArt.h
- Private/Show/S2CShowDirector.cpp / Public/Show/S2CShowDirector.h 는 조명·플래시·스크린 함수(DriveBeams, Flash 관련, UpdateScreens, FindRig)만.
  HandleKeys, MoveToSeat, BeginPlay 의 HUD·라이브러리 부분은 건드리지 않는다(Claude Code 가 동시에 고침).
- ue5/Content/Porting/** 재질·인스턴스, ue5/Content/Maps/TokyoDomeGeneral.umap (create_dome_show.py 를 에디터 커맨드렛으로 다시 돌려서)
- ue5/Config/DefaultEngine.ini 는 렌더링 cvar 줄만
수정 금지: src/ (웹), Private/Audio/**, Public/Audio/**, Private/App/**, Public/App/**, Song2Concert.Build.cs, .uproject.
git commit / push / 브랜치 변경 금지(Claude Code 가 검토 후 합친다). UnrealEditor GUI 는 띄우지 않는다(커맨드렛·-game·패키지만).
개인 음원은 쓰지 않는다.

테스트 자원 (이 워크트리에는 .ue5-local 이 없으니 절대 경로로 쓴다)
- 테스트 곡: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\.ue5-local\test-audio\pop-structure-44k.wav
  (곡 맵: 프리 30.65–44.93 s, 44.93 s 코러스 진입). 웹 기준 캡처: ...\ue5-first-session\.ue5-local\captures\show-review\
- 빌드: "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" Song2ConcertEditor Win64 Development
  "-Project=C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-visuals\ue5\Song2Concert.uproject" -WaitMutex
- 패키지: & .\ue5\scripts\Package-Win64.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.8'   (약 5분, 결과 .ue5-local\packages\<시각>)
- 실행·캡처: & .\ue5\scripts\Run-Packaged.ps1 -Executable <패키지 exe> -Seconds 30 -ResX 2560 -ResY 1440 -ExecCmds 'r.SetRes 2560x1440w'
  -ExtraArgs @('-S2CPlay=<테스트 곡>','-S2CShotAt=44.95,46.0','-S2CShotDir=<폴더>')  /  지직거림: -Shots 12 -ShotInterval 0.25 와
  -ExtraArgs @('-S2CPlay=<테스트 곡>','-S2CFreezeAt=38') 후 python ue5/scripts/temporal_noise.py <run 폴더>
- 웹·UE 나란히: python ue5/scripts/pair_sheet.py <web 폴더> <ue 폴더> <out.jpg>
- 자동화 7개가 계속 통과해야 함: UnrealEditor-Cmd.exe <uproject> -ExecCmds="Automation RunTests Song2Concert; Quit" -unattended -nop4 -nosplash -nullrhi -stdout

결과 보고 (docs/ue5/VISUALS-ANTIGRAVITY.md 에 쓰고 채팅에도 요약)
1) 항목별: 원인, 바꾼 파일·값, 전/후 캡처 경로(같은 시점·같은 좌석), 지직거림은 temporal_noise 수치 전/후
2) GPU 프레임타임 전/후(QHD, 같은 장면), 자동화 7개 결과, 마지막 패키지 이름
3) 못 한 것과 판단이 필요한 것
```

## Claude Code 쪽 진행

이 워크트리에서 1·2·3·5·8b와 HIT 키 `=`를 고친다. 끝나면 `antigravity/ue5-visuals`의 변경을 검토해 합치고, 합친 패키지로 다시 캡처한다.
