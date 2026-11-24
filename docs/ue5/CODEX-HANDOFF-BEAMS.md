# Codex 1시간 작업 안내: 도쿄 돔 빔을 실제 공연처럼

2026-11-23 · Claude Code 작성. Claude Code가 사용량 한도로 약 1시간 쉬는 동안 Codex가 이어서 할 작업이다. 아래 "프롬프트" 블록을 Codex에 그대로 붙여 넣으면 된다.

## 지금 상태 (2026-11-23 밤)

- UE 5.8.4 C++ 프로젝트 `ue5/`에서 도쿄 돔 일반 모드 맵 `/Game/Maps/TokyoDomeGeneral`이 돌아간다. 구조물, 지붕 막, 관객 45,678명, 응원봉 46,761개, 무대 장비, 빔 216개, 실광, 헤이즈가 있다.
- 음원 재생(Codex F), 곡 분석(Antigravity G), 조명 디렉터(Claude Code)가 연결되어 있다. 게임·에디터 빌드 통과, 자동화 테스트 5/5 통과.
- 자세한 기록은 `docs/ue5/HANDOFF.md`의 "관객·지붕·조명·음원 재생" 절.
- **사용자 평가: "빔이 여전히 상당히 부자연스럽다."** 이 문제가 이번 1시간 작업의 핵심이다.

## 관련 파일

| 파일 | 역할 |
| --- | --- |
| `ue5/scripts/create_dome_show.py` | 빔 원뿔 메시(`SM_S2C_BeamCone`, +X로 1 m, 꼭짓점이 원점), 빔 재질 `M_S2C_Beam`(`BEAM_HLSL`), 장비 종류별 반각·길이(`FIXTURES`), 실광·헤이즈·후처리를 만들어 맵 `Show` 폴더에 배치 |
| `ue5/Source/Song2Concert/Public/Show/S2CShowDirector.h`, `Private/Show/S2CShowDirector.cpp` | 매 프레임 섹션별 빔 목표(`TargetFor`), 색(`ColourFor`), 세기(`LevelFor`), 모터(`DriveBeams`), 실광·헤이즈(`DriveLights`) |
| `docs/ue5/lighting/LIGHT_SYNC_SPEC.md` | 웹 조명 사양(장비 수·위치·반각·세기·섹션별 패턴, 근거 줄 번호) |
| `src/three/show.js`, `src/three/rig.js`, `src/three/concert-production.js` | 웹 원본(읽기 전용) |
| `.ue5-local/export/dome/venue.json` | 장비 하우징(`I_beam_head_*`, `I_beam_yoke_*`, `I_spot_head_*` 등)과 렌즈(`I_Mesh_137–141`)의 인스턴스 변환 |

## 부자연스러운 원인 (Claude Code의 진단, 검증 필요)

1. **헤드가 움직이지 않는다.** 빔 방향은 바뀌는데 무빙 헤드의 요크·헤드 메시(HISM `I_*_yoke_*`, `I_*_head_*`, 맵 `TokyoDome_Instanced` 액터)는 고정이다.
2. **빔이 너무 많이 동시에 켜진다.** 원뿔 216개(특히 워시 147개)가 겹쳐 무대 앞이 하얗게 포화된다. 실제 공연은 섹션마다 일부 그룹만 쓴다.
3. **폭과 길이가 실제와 다르다.** 웹 반각(빔 .025, 스폿 .10, 워시 .22, PAR .20 rad)과 길이(빔 70 m, 스폿 45 m, 워시 16 m, PAR 14 m, 4층 110 m)를 그대로 쓴다. 실제 빔 등기구는 전각 2–4°에 거의 평행한 기둥이고, 워시는 연무에서 넓고 흐린 원뿔이다.
4. **연무와 따로 논다.** 빔 밝기는 재질 안의 높이·노이즈로만 정해지고 헤이즈 밀도(`DriveLights`의 `Haze`)와 연결돼 있지 않다. 연무 질감(노이즈 0.55–1.45)도 단조롭다.
5. **색과 노출.** 가산 합성이 포화되면 색이 하얗게 날아가고, 팔레트가 과포화되어 보일 수 있다.

## 확인 방법

```powershell
$wt = 'C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session'
$ue = 'C:\Program Files\Epic Games\UE_5.8'
# 1) 재질·리그 다시 만들기 (8초 내외)
& "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$wt\ue5\Song2Concert.uproject" -run=pythonscript "-script=$wt\ue5\scripts\create_dome_show.py" -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
# 2) C++ 수정 시 에디터 타깃 빌드 (약 1분)
& "$ue\Engine\Build\BatchFiles\Build.bat" Song2ConcertEditor Win64 Development "-Project=$wt\ue5\Song2Concert.uproject" -WaitMutex
# 3) chorus 시점 캡처 (A25 6열 4번 카메라, 약 1분). -S2CPreview=28 → 50초 뒤 chorus
& "$wt\ue5\scripts\Capture-EditorGame.ps1" -EngineRoot $ue -Map /Game/Maps/TokyoDomeGeneral -Name beams-chorus -Seconds 50 -OutDir "$wt\.ue5-local\captures\codex-beams" -ExtraArgs @('-S2CPreview=28') -ExecCmds 'stat unit'
#    verse는 -S2CPreview=0, pre는 -S2CPreview=14, break는 -S2CPreview=38 정도 (120 BPM, 24마디 순환 폴백)
# 4) 실제 곡 재생으로 확인
& "$wt\ue5\scripts\Capture-EditorGame.ps1" -EngineRoot $ue -Map /Game/Maps/TokyoDomeGeneral -Name beams-song -Seconds 60 -OutDir "$wt\.ue5-local\captures\codex-beams" -ExtraArgs @("-S2CPlay=$wt\.ue5-local\test-audio\pop-structure-44k.wav")
```

현재 기준 캡처는 `.ue5-local\captures\dome-show\ue-show9.png`(chorus)다.

## 프롬프트 (Codex에 그대로 붙여 넣기)

```text
작업 폴더: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session
Unreal Engine 5.8.4 C++ 프로젝트 ue5/Song2Concert.uproject 의 도쿄 돔 공연 빔을 실제 콘서트 사진·영상처럼 자연스럽게 만드세요.
사용자는 현재 빔이 "상당히 부자연스럽다"고 평가했습니다. 그래픽 사실감이 최우선이고, 목표 장비는 i7-8700 + RTX 2070 8GB, 2560x1440 60fps입니다.
작업 시간은 약 1시간입니다. 가장 효과가 큰 것부터 하세요.

먼저 읽을 것: docs/ue5/CODEX-HANDOFF-BEAMS.md(현재 상태, 진단, 확인 명령), docs/ue5/HANDOFF.md 의 "관객·지붕·조명·음원 재생" 절,
docs/ue5/lighting/LIGHT_SYNC_SPEC.md §3–4, ue5/scripts/create_dome_show.py, ue5/Source/Song2Concert/*/Show/S2CShowDirector.*

수정해도 되는 곳: ue5/scripts/create_dome_show.py, ue5/Source/Song2Concert/Public/Show/**, ue5/Source/Song2Concert/Private/Show/**,
새 파일 docs/ue5/lighting/BEAMS_CODEX.md. 필요하면 새 Python 스크립트 ue5/scripts/*.py 추가 가능.
수정 금지: src/ (웹), Audio/, Analysis/, S2CPlaybackTypes.h, Song2Concert.Build.cs, .uproject, 다른 ue5/scripts 파일. git commit/push 금지.
UnrealEditor GUI는 띄우지 말고 위 문서의 커맨드렛·캡처 명령만 쓰세요. 개인 음원 파일은 쓰지 마세요.

해야 할 것
1) 현재 상태를 chorus/verse/pre/break 네 시점에서 캡처하고(문서의 -S2CPreview 값), 실제 콘서트 빔과 다른 점을 구체적으로 적으세요.
2) 가장 효과가 큰 개선부터 구현하세요. 후보(문서의 진단 1–5):
   - 무빙 헤드의 요크·헤드 인스턴스를 빔 방향에 맞춰 팬·틸트로 돌리기(빔 원점은 렌즈 위치 그대로)
   - 섹션별로 켜는 장비 그룹을 줄이고(웹 show.js 섹션 표 참고), 워시 원뿔은 훨씬 흐리고 넓게
   - 장비 종류별 실제 빔 폭·길이·감쇠, 연무 밀도와 빔 밝기 연동, 연무 질감 개선(시간에 따라 흐르는 넓은 결 + 고운 결)
   - 가산 포화 억제(톤), 렌즈 핫스폿과 블룸의 자연스러운 크기
   - 실광(SpotLight)은 성능 예산상 소수만 그림자·볼류메트릭(docs/ue5/render/QHD60_PROPOSAL_GPT62SOL.md 참고)
3) 각 변경 후 같은 시점을 다시 캡처해 전후를 비교하세요. stat unit의 GPU 시간이 크게 늘면(에디터 1280x720 기준 +3 ms 이상) 이유를 적으세요.
4) 에디터 타깃 빌드와 "Automation RunTests Song2Concert"(5개)가 계속 통과해야 합니다.

결과 형식(사용자에게 그대로 전달)
1) 바꾼 파일 목록 2) 전후 캡처 파일 경로(.ue5-local/captures/codex-beams/)와 각 시점에서 무엇이 달라졌는지
3) stat unit GPU 시간 전후 4) 빌드·자동화 테스트 결과 5) 남은 부자연스러움과 다음에 할 일, 미확인 항목
```
