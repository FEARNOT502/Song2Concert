# Antigravity 작업: 관객 림·워시, 360 빔 모양

2026-11-30 · Claude Code가 작성했다. 처음부터 끝까지 읽고 진행한다. 보고와 문서는 한국어로 쓴다.

## 작업 위치

- 작업 트리: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-stage3-ag`
- 브랜치: `antigravity/ue5-stage3`. 통합 브랜치 `claude/ue5-integrate`(`a2c32f3f`)에서 갈라졌고, 모든 베뉴가 한 패키지에 들어 있다.
- 이 작업 트리에서만 작업하고, 커밋도 이 브랜치에만 한다. push, main 병합, `git stash`는 하지 않는다.
- 같은 시간에 Codex가 `codex/ue5-stage3`에서 시어터 리그(디렉터의 시어터 부분)를 고친다. Claude Code는 오디오와 HUD를 고친다.

## 할 일

### 1. 관객 림·워시 (모든 베뉴)

- 웹 관객 셰이더(`src/three/people.js`)에는 두 효과가 있다.
  - `uRimColor`·`uRim`: 무대 쪽에서 들어오는 빛이 관객 윤곽(뒤통수·어깨)에 비치는 것. 기본 0xffa060, `rim * back * back`
  - `uWash`: 조명 색이 관객 전체에 깔리는 것
- 웹은 이 값을 곡·조명 상태에 따라 매 프레임 바꾼다. `src/three/stage.js`나 `concert-production.js`에서 `crowdUniforms`/`cu.` 사용처를 찾는다.
- UE 관객은 공용 재질 `/Game/Porting/Materials/M_S2C_Person`(`ue5/scripts/create_dome_crowd.py`의 `build_person_material`)을 쓴다. 재생 중에는 거의 검게 보인다.
- 할 것:
  - 이 재질에 림·워시 항을 더한다. MPC `/Game/Porting/Show/MPC_S2CShow`에 `CrowdRimColor`, `CrowdRim`, `CrowdWash` 같은 파라미터를 더한다.
  - 디렉터(`ue5/Source/Song2Concert/Private/Show/S2CShowDirector.cpp`)가 웹과 같은 식으로 매 프레임 넣게 한다. 디렉터 수정은 MPC 값을 쓰는 부분만 최소로 한다.
  - 재질 그래프는 스크립트로 다시 만든다. `create_dome_crowd.py`를 고치거나, 새 스크립트 `ue5/scripts/update_person_material.py`를 만든다.
- 공용 재질이므로 모든 맵(돔 2, 아레나 2, 스타디움 2, KSPO 2, 시어터 2, 클럽)에서 관객이 정상인지, 재생 중 윤곽이 웹처럼 보이는지 웹·UE 같은 시점 비교로 확인한다.

### 2. 360 빔 모양과 밝기 (KSPO 360, 아레나 360)

- Codex 2단계 비교에서 남은 차이:
  - 프리코러스(42초) UE가 웹보다 어둡다.
  - 코러스(52초) 객석 위를 가로지르는 빔 교차 패턴이 웹과 다르다. 웹은 빔이 넓게 교차한다.
- 현재 비교 시트:
  - `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-stage2-codex\.ue5-local\captures\stage2-final\KspoDome360\pair-full.jpg`
  - `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-stage2-codex\.ue5-local\captures\stage2-final\Arena360\pair-full.jpg`
- 빔 볼륨 세기·폭·헤이즈와 360 리그의 조준·팬 범위를 웹에 맞춘다. 고칠 곳:
  - `ue5/scripts/venues/KspoDome360/create_show.py`, `ue5/scripts/venues/Arena360/create_show.py`
  - 베뉴 MI
  - 필요하면 디렉터의 360 큐
- 이전에 네가 했던 시각 보정 방식(`docs/ue5/VISUALS-ANTIGRAVITY.md`)과 같은 기준으로 지직거림이 생기지 않게 한다.

## 범위

- 고쳐도 되는 것:
  - `M_S2C_Person`과 MPC
  - `ue5/scripts/create_dome_crowd.py` 또는 새 재질 스크립트
  - `ue5/scripts/venues/KspoDome360/**`, `Arena360/**`, `/Game/Porting/KspoDome360/**`, `/Game/Porting/Arena360/**`
  - 디렉터의 MPC·360 큐 부분
- 고치지 말 것:
  - `Private/Audio/**`, `Private/App/**`
  - 디렉터의 시어터 리그 부분(Codex 담당)
  - 다른 공용 재질(`M_S2C_Beam` 등). 꼭 바꿔야 하면 보고서에 이유를 적고, 모든 맵 회귀 캡처로 확인한다.

## 실행 방법

- 에디터 빌드:
  ```
  Build.bat Song2ConcertEditor Win64 Development -Project=<worktree>\ue5\Song2Concert.uproject -WaitMutex
  ```
  엔진은 `C:\Program Files\Epic Games\UE_5.8`이다. 새 작업 트리라 첫 빌드는 10분쯤 걸린다.
- 패키징: `ue5/scripts/Package-Win64.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.8'`
- 캡처:
  - 패키지의 실제 게임 exe(`Windows\Song2Concert\Binaries\Win64\Song2Concert.exe`, 첫 인자 `Song2Concert`)로 띄운다.
  - 인자:
    ```
    /Game/Maps/<Map> -abslog=<로그> -windowed -ForceRes -S2CNoHud -S2CPlay=<WAV> -S2CShotAt=20,42,52 -S2CShotDir=<폴더>
    ```
  - 내가 띄운 PID만 닫는다.
  - WAV: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\.ue5-local\test-audio\pop-structure-44k.wav`
  - 웹은 각 베뉴 폴더의 `capture-web-show.mjs`로 찍는다. 비교 시트는 `ue5/scripts/pair_sheet.py`로 만든다.
- 맵을 스크립트로 다시 만들 때 `assemble_map` 뒤의 단계(crowd, show, screens)도 다시 돌린다.

## 완료와 보고

- `docs/ue5/VENUE-FRAMEWORK-PLAN.md`와 관련 베뉴 REPORT에 고친 것, 비교 시트 경로, 남은 차이를 적는다.
- 최종 패키지에서 13가지 경우가 멈추지 않고 열리는지 확인한다.
  - 맵 11개: KspoDome, KspoDome360, TokyoDomeGeneral, TokyoDome360, Arena, Arena360, Stadium, Stadium360, Theater, TheaterOp, Club
  - `Arena?S2CSeat=FOH`, `Theater?S2CSeat=1F-1000-1`
- 자동화는 8/8이어야 한다.
- 항목마다 나눠 `antigravity/ue5-stage3`에 커밋한다.
