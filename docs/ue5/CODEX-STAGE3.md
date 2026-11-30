# Codex 작업: 시어터 곡 구간별 리그·무대 세트 색

2026-11-30 · Claude Code가 작성했다. 처음부터 끝까지 읽고 진행한다. 보고와 문서는 한국어로 쓴다.

## 작업 위치

- 작업 트리: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-stage3-codex`
- 브랜치: `codex/ue5-stage3`. 통합 브랜치 `claude/ue5-integrate`(`a2c32f3f`)에서 갈라졌고, 모든 베뉴와 네 2단계 작업이 들어 있다.
- 이 작업 트리에서만 작업하고, 커밋도 이 브랜치에만 한다. push, main 병합, `git stash`는 하지 않는다.
- 같은 시간에 Antigravity가 `antigravity/ue5-stage3`에서 관객 셰이더(`M_S2C_Person`)와 360 빔 모양을 고친다. Claude Code는 오디오(재생 중 IR 교체)와 HUD를 고친다. 아래 범위 밖은 건드리지 않는다.

## 할 일

`docs/ue5/venues/Theater/REPORT.md`와 `TheaterOp/REPORT.md`의 "Claude Code에 요청" 중 아직 남은 것이 대상이다. 2단계에서 객석등 페이드는 했다.

1. **시어터 리그를 곡 구간에 맞춰 구동**
   - OPEN PIT(뮤지컬): 추적등 2개와 그 빔, 선반 워시, 작업대 키
   - OP SEATING(콘서트): 백라이트 무빙 8, 측면 붐 10, 윙 4, FOH 14, 추적등 2
   - 웹이 구간(verse/pre/chorus/break)마다 색·세기·각도를 바꾸는 방식(`src/three/venues/theater*.js`, `src/three/concert-production.js`의 theater 분기, 큐 시스템)을 따른다.
   - UE 디렉터에서 시어터 리그를 찾는 방법은 태그나 `<key>.ue.json`처럼 데이터로 정한다. 돔 이름 하드코딩은 하지 않는다.
2. **무대 세트·선반의 구간별 색**
   - OPEN PIT 선반이 웹은 구간마다 청록·초록으로 바뀌는데 UE는 파란색으로 고정이다.
   - 무대 세트 색도 웹처럼 바꾼다.
   - 렌즈 인스턴스(`I_Mesh_98`, `I_Mesh_104`)의 인스턴스별 색도 적용한다.
3. **확인**
   - 시어터 두 맵에서 웹·UE 같은 곡 시점 비교 시트를 만든다. 시점은 20/42/52초와 break 구간 하나다.
   - 도구: `docs/ue5/venues/Theater*/capture-web-show.mjs`, `ue5/scripts/pair_sheet.py`
   - 구간마다 색·빔이 바뀌는지 본다.

## 범위

- 고쳐도 되는 것:
  - `ue5/Source/Song2Concert/Private/Show/**`, `Public/Show/**`(디렉터·리그)
  - `ue5/scripts/venues/Theater*/**`
  - `/Game/Porting/Theater*/**`
- 고치지 말 것:
  - `Private/Audio/**`
  - `Private/App/**`(HUD, Claude Code가 고침)
  - `/Game/Porting/Materials/M_S2C_Person`(Antigravity가 고침)
  - 다른 베뉴의 쇼 동작. 바꾸게 되면 그 맵들도 비교 캡처로 회귀가 없는지 확인한다.

## 실행 방법

- 에디터 빌드:
  ```
  Build.bat Song2ConcertEditor Win64 Development -Project=<worktree>\ue5\Song2Concert.uproject -WaitMutex
  ```
  새 작업 트리라 첫 빌드는 10분쯤 걸린다.
- 패키징: `ue5/scripts/Package-Win64.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.8'`. UAT 뮤텍스를 기다리고, 충돌하면 다시 시도한다.
- 캡처:
  - 패키지의 실제 게임 exe(`Windows\Song2Concert\Binaries\Win64\Song2Concert.exe`, 첫 인자 `Song2Concert`)로 띄운다.
  - 인자:
    ```
    /Game/Maps/<Map> -abslog=<로그> -windowed -ForceRes -S2CNoHud -S2CPlay=<WAV> -S2CShotAt=<초,…> -S2CShotDir=<폴더>
    ```
  - 내가 띄운 PID만 닫는다.
  - WAV: `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session\.ue5-local\test-audio\pop-structure-44k.wav`
- 맵을 스크립트로 다시 만들 때 `assemble_map` 뒤의 단계(crowd, show, screens)도 다시 돌린다.
- 자동화: 에디터 커맨드렛 `Automation RunTests Song2Concert`, 8/8

## 완료와 보고

- `docs/ue5/venues/Theater/REPORT.md`, `TheaterOp/REPORT.md`, `docs/ue5/VENUE-FRAMEWORK-PLAN.md`에 고친 것, 비교 시트 경로, 남은 차이를 적는다.
- 최종 패키지에서 13가지 경우가 멈추지 않고 열리는지 다시 확인한다.
  - 맵 11개: KspoDome, KspoDome360, TokyoDomeGeneral, TokyoDome360, Arena, Arena360, Stadium, Stadium360, Theater, TheaterOp, Club
  - `Arena?S2CSeat=FOH`, `Theater?S2CSeat=1F-1000-1`
- 항목마다 나눠 `codex/ue5-stage3`에 커밋한다.
