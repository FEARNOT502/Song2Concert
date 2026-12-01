# Codex 작업: 스타디움 GENERAL 돌출무대 다리 밑으로 걸어 지나가기

2026-12-01 · Claude Code가 작성했다. 처음부터 끝까지 읽고 진행한다. 보고와 문서는 한국어로 쓴다.

## 작업 위치

- 작업 트리: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-stadium-span-codex`
- 브랜치: `codex/ue5-stadium-span`. 통합 브랜치 `claude/ue5-integrate`의 `1189356a`에서 갈라졌다.
- 이 작업 트리에서만 작업하고 커밋도 이 브랜치에만 한다. push, main 병합, `git stash`는 하지 않는다.
- 같은 시간에 Claude Code가 통합 작업 트리에서 오디오·HUD·KSPO 밝기·FOH 화면을 고치고 패키지를 만든다. 아래 범위 밖은 건드리지 않는다.

## 문제

- 스타디움 GENERAL(`/Game/Maps/Stadium`)에서 걷기 모드로 돌출무대(thrust)를 잇는 다리(span) 밑을 지나갈 수 없다. 사용자가 직접 겪었다.
- 웹(`src/three/venues/stadium*.js`)에서는 다리 밑으로 지나간다.
  - 웹 기준 다리: z 46~50 m, x ±24 m(±3.3 m), 밑면 높이 2.14 m
  - 경사로: z 41~46, 50~55
- UE 걷기의 눈높이는 171 cm, 점프는 없다(`Private/Show/S2CWalk.cpp`).
- 원인은 아직 모른다. 다음 중 하나로 짐작한다. 직접 확인해서 정한다.
  - 다리·경사로 메시의 단순 콜리전(자동 볼록 껍질)이 밑 공간을 막음
  - 걷기 캡슐 높이가 밑면 2.14 m보다 큼
  - 지면 탐색(`ProbeGround`)이 다리 윗면을 바닥으로 잡아 위로 올려 버림

## 할 일

1. **원인 찾기**
   - 걷기 탐침 파일이 `.ue5-local/stadium-span.json`에 있다. 다리 밑을 ±x로 가로지르는 6개 선이다.
   - 좌표는 UE cm이다. `x`, `y`는 시작점, `ux`, `uy`는 방향, `L`은 m 단위 길이다.
   - 실행 인자: `-S2CGroundProbe=<그 파일 절대경로>`. 결과는 로그의 `S2CWalkProbe` 줄로 나온다.
   - 탐침 좌표가 실제 다리 위치와 맞는지부터 확인하고, 틀리면 고친다.
   - 무엇이 막는지(액터·컴포넌트·메시 이름, 콜리전 설정)를 로그나 에디터 파이썬으로 밝힌다.
2. **고치기**
   - 원인에 맞게 고친다. 예:
     - 다리·경사로 메시의 콜리전을 복합(complex-as-simple)으로 바꾸는 스크립트를 `ue5/scripts/venues/stadium/`에 추가해 맵 파이프라인에 넣는다.
     - 캡슐·지면 탐색을 고친다.
   - 걷기 코드(`S2CWalk.*`)를 바꾸면 돔(TokyoDomeGeneral), 아레나, KSPO 걷기 탐침에서 회귀가 없어야 한다.
     - 돔 4층 탐침은 42개 통과가 기준이다.
     - FOH 장비(콘솔 등)는 계속 막혀야 한다.
   - 다리 윗면(무대)은 여전히 걸어 올라갈 수 있는지, 아니면 웹처럼 막는지 웹 동작에 맞춘다.
   - 스타디움 360(`Stadium360`)도 같은 다리가 있으면 같이 고친다.
3. **확인**
   - 패키지 게임에서 탐침 6개가 모두 다리 밑을 통과해야 한다.
   - 다리 밑에서 무대 쪽을 보는 스크린숏을 찍는다. `-S2CSeat=` 또는 탐침 위치를 쓴다.
   - 자동화 `Automation RunTests Song2Concert`는 8/8이어야 한다.

## 범위

- 고쳐도 되는 것:
  - `ue5/scripts/venues/stadium*/**`
  - `/Game/Porting/Stadium*/**`, `/Game/Maps/Stadium*.umap`
  - `ue5/Source/Song2Concert/Private/Show/S2CWalk.*`, `Public/Show/S2CWalk.h`. 고치면 위 회귀 확인 필수.
- 고치지 말 것:
  - `Private/Audio/**`, `Private/App/**`(Claude Code가 고침)
  - `S2CShowDirector.*`, `S2CFanMap.*`, `S2CFohScreens*`
  - 다른 베뉴의 에셋

## 실행 방법

- 에디터 빌드:
  ```
  "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" Song2ConcertEditor Win64 Development -Project=<worktree>\ue5\Song2Concert.uproject -WaitMutex
  ```
  새 작업 트리라 첫 빌드는 10분쯤 걸린다.
- 패키징: `ue5/scripts/Package-Win64.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.8'`.
  - UAT 뮤텍스를 기다리고, 충돌하면 다시 시도한다.
  - Claude Code도 같은 시간에 패키징하므로 겹치면 기다린다.
- 게임 실행:
  - 패키지의 실제 게임 exe(`.ue5-local\packages\<최신>\Windows\Song2Concert\Binaries\Win64\Song2Concert.exe`, 첫 인자 `Song2Concert`)로 띄운다. 바깥 `Song2Concert.exe`는 바로 끝나는 부트스트랩이다.
  - 인자:
    ```
    /Game/Maps/Stadium -abslog=<로그> -windowed -ResX=1600 -ResY=900 -ForceRes -S2CNoHud -S2CGroundProbe=<json>
    ```
  - 스크린숏 인자: `-S2CShotAt=<초> -S2CShotDir=<폴더>`, `-S2CPitch=<도>`
  - 내가 띄운 PID만 닫는다.
- 맵을 스크립트로 다시 만들면 `assemble_map` 뒤의 단계(crowd, show, screens)도 다시 돌린다. `Run-Pipeline.ps1` 출력은 잘라 보지 않는다(`Select-Object -First` 금지, 예전에 파이프라인이 중간에 끊겼다).
- 디스크 여유가 90 GB쯤이다. 패키지는 최신 1개만 남긴다.

## 끝나면

- `docs/ue5/venues/stadium/REPORT.md`(없으면 만든다)에 원인, 고친 것, 탐침 결과를 적는다.
- `docs/ue5/VENUE-FRAMEWORK-PLAN.md` 진행 기록에 한 줄 추가한다.
- `codex/ue5-stadium-span`에 항목별로 커밋한다. push는 하지 않는다.
- 채팅 보고는 한국어로 짧게: 원인, 고친 파일, 탐침 결과, 남은 문제.
