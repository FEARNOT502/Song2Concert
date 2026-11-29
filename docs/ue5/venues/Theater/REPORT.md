# 시어터 OPEN PIT UE 이식

웹 `theater` · `general`의 피커 기본 좌석인 **1F 9열 23번**을 기준으로 한다. OPEN PIT와 OP SEATING은 웹에서 서로 다른 공연 연출을 사용한다.

## 웹 내보내기

- 좌석 피커의 층별 SVG와 좌석 카탈로그를 내보냈다. 1F 990석, 2F 430석, 3F 270석으로 총 1,690곳이다. 실제 고정 의자는 1,672개이며, 휠체어 공간 18곳이 카탈로그와 의자 수의 차이다.
- 장면의 일반 메시 129개, 인스턴스 원형 91개, 인스턴스 7,319개를 내보냈다. 의자 두 파트의 인스턴스 변환은 서로 일치한다. OPEN PIT의 장면에는 LED 화면이 없다.
- 첫 내보내기에서 무대 세트의 양자화된 정점 좌표가 월드 변환 중 정수 범위를 넘었다. 위치·법선·접선을 실수형으로 읽은 뒤 변환하도록 고쳤다. 새 GLB에서 무대 세트 메시 12개의 월드 경계가 무대 위치에 들어오는 것을 확인했다.
- 플라스크 원형 역시 양자화 좌표를 사용했다. 내보내기에서 47그룹의 미세한 보정 배율을 소수 네 자리로 반올림해 플라스크가 사라졌다. 원형 좌표를 정규화하고 그 역배율을 인스턴스에 반영해 위치와 실물 크기를 복원한다. 웹 원본에는 플라스크 몸체 1,481개, 유리 목 1,481개, 코르크·유리 마개 545개가 있다.
- 웹 카메라 눈 위치는 `[-0.5013, 1.974, 19.6305]`m, 목표는 `[0, 3.23, -1]`m, 수직 FOV는 54°다. 웹 좌석 내보내기는 640×260 캔버스에서 읽었고, UE 카메라는 같은 수직 FOV를 데스크톱 QHD 16:9로 환산한다.
- 관객 1,414명의 월드 변환과 개인별 상의·피부·머리 색, 통로 표시점 76개를 내보냈다. 관객은 요청에 따라 **도쿄 돔 UE의 `P_h0_seated`부터 `P_h3_seated`까지 네 가지 앉은 메시**를 참조한다.

## UE 조립과 검증

- Interchange가 장면 메시 220개와 텍스처 48개를 임포트했다. 조명 보정 후 재질 변환에서 전용 재질 인스턴스 84개를 적용했다.
- 구조 액터 129개, 인스턴스 컴포넌트 91개와 인스턴스 7,319개를 배치했다. 좌석 인스턴스 3,344개가 웹의 고정 의자 1,672개와 일치한다. 관객은 총 1,414명으로, 각 그룹은 돔의 기존 앉은 메시를 참조하고 시어터 웹에서 읽은 변환과 색 7개 값을 적용한다.
- 웹 조명을 정지·재생 상태에서 각각 계측했다. 재생 시 작업대 키 1개, 선반 워시 2개, 무대 추적등 2개와 그 빔 2개가 남는다. UE에는 이 배치와 통로 표시점 76개를 적용했다. 스크린 커맨드렛에서 LED 0개를 확인했다.
- 기존 객석 스폿 11개에 더해 벽·발코니·복도·막의 광원을 34개 스폿으로 표현하고 모두 `S2C.HouseSpot`을 붙였다. 여기에는 원본의 사각광원 4개, 점광원 11개, 스폿 8개가 포함된다. 재생 중 객석 광원과 장식 발광이 `House` 값에 따라 내려가며 피난 표지와 통로 표시등을 유지한다.

## Claude Code(서브에이전트) 마무리 작업

Codex가 멈춘 뒤 Claude Code(서브에이전트)가 아래를 더했다. 아래 수치는 최종 패키지 기준이다.

- **걷기 충돌**: `ue5/scripts/venues/Theater/fix_collision.py`를 새로 만들었다. `/Game/Porting/Theater/Venue/Structure`의 Nanite 메시 128개를 폴백 `PERCENT_TRIANGLES` 100%로 바꿨다. 반투명이라 Nanite가 꺼진 1개는 그대로 두었다. 42개 메시의 폴백 삼각형이 늘었다. 예를 들어 `S_mesh_0_1_1`은 2,058개에서 34,248개, `S_Mesh_62`는 1,038개에서 12,180개가 됐다. 로그는 `.ue5-local/logs/theater-claude-fix_collision.log`다. 패키지 안에서 직접 걸으며 확인하지는 않았다.
- **빔과 노출**: 웹은 고정 노출(`grade.exposure 1.25`)로 그리지만, UE의 자동 노출은 어두운 객석에서 화면을 끌어올렸다. 그래서 추적등 빔이 웹의 약 13~15배, 선반이 6~8배 밝았다(선형 평균). 빔 셰이더의 문제가 아니었다. 패키지 맵에 `r.ExposureOffset`을 주어 값을 찾았고, `create_show.py`의 PPV에 `auto_exposure_bias = −2.0`을 넣었다(같은 값을 PPV에 넣으면 커맨드 변수보다 어두워 −2.7이 아닌 −2.0으로 맞췄다). 빔 재질은 공용 `M_S2C_Beam` 그대로다.
- **정지 상태의 객석등 복귀**: 곡이 끝난 뒤(곡 142.5초) 디렉터 로그가 `playing=0 house=1.000`이고, 화면에서 벽 그레이저·발코니 램프·객석이 다시 밝아진 것을 확인했다(`.ue5-local/runs/20261126-015818/printwindow.png`, 최종 패키지, 실행 후 215초).

## 패키지

- 최종 Win64 Development 패키지는 `20261126-014846-791-35356`이다. `/Game/Maps/Theater`와 `/Game/Maps/TheaterOp`이 함께 들어 있다. `Package-Win64.ps1`(`-WaitForUATMutex`) BuildCookRun 242.00초, UAT 종료 코드 0이다. `DefaultGame.ini`에 `+MapsToCook=(FilePath="/Game/Maps/TheaterOp")` 한 줄을 더했다.
- 같은 날 중간 패키지 `20261126-002256-830-35676`(타워 제거 전), `20261126-011623-750-3964`(노출 보정 전), `20261126-013227-537-34872`(노출 −2.7)를 거쳤다. 모두 종료 코드 0이다.
- `/Game/Maps/Theater`를 열어 WAV를 끝까지 재생했고 게임과 부트스트랩이 종료 코드 0으로 끝났다.
- Codex의 이전 패키지는 `20261125-233602-099-32176`(객석 소등), `20261125-231356-847-34028`(플라스크)이다.

## QHD GPU

- 최종 패키지, RTX 2070, QHD(2560×1440) 창, 내부 렌더 75%(1920×1080), 재생 중 `stat unit`에서 **GPU 10.01 ms**를 기록했다. 같은 프레임의 Frame은 31.88 ms, Draw는 33.89 ms로, 같은 PC에서 돌던 다른 작업 트리 작업의 영향으로 보인다. 캡처는 `.ue5-local/runs/20261126-020344/printwindow.png`다. Codex의 이전 측정은 내부 렌더 100%에서 GPU 17.09 ms였다.

## 자동화

- 에디터 커맨드렛(`UnrealEditor-Cmd … -nullrhi -ExecCmds="Automation RunTests Song2Concert; Quit"`)에서 `Song2Concert` 자동화 **7/7 Success**, `TEST COMPLETE. EXIT CODE: 0`이다. 테스트 전 엔진 시작 구간에 `Condition failed` 15줄이 있다(이전과 같음). 로그는 `.ue5-local/logs/theater-claude-automation.log`다.
- 패키지 exe로 돌리면 테스트가 3개만 잡힌다. 그중 `SongMapVectors`와 `Palette`는 패키지에 없는 `docs/ue5/analysis/vectors/*.raw`와 `docs/ue5/palette/expected.json`을 찾지 못해 실패한다(종료 코드 −1). 콘텐츠 문제가 아니라 테스트 자료 경로 문제다. 이전 보고들도 에디터에서 7/7을 쟀다.

## 웹 비교 조건

- 웹은 896×504 데스크톱 레이아웃과 웹 기본 저품질 프리셋을 사용했다. 1F 9열 23번에서 실제 WAV(`pop-structure-44k.wav`)를 재생한 뒤, 20초(verse), 42초(pre), 52초(chorus)를 웹과 UE에서 같은 시각으로 비교했다. UE는 1600×900, `-S2CNoHud`다.
- 최종 시트는 `.ue5-local/captures/theater/pair-final.jpg`다. 노출 보정 전 시트는 `.ue5-local/captures/theater/pair-claude.jpg`다. Codex의 이전 시트는 `pair-before-house-blackout.jpg`와 `pair-musical-20s.jpg`다.
- 최종 패키지에서 선형 평균 밝기는 웹 대비 추적등 빔 구역 0.55–0.66배, 선반 0.94–1.25배, 작업대 1.15–1.47배다. 보정 전에는 각각 13–15배, 6–8배, 약 4.7배였다. 빔은 부드러운 원뿔로 위에서 무대로 내려오고 끝으로 갈수록 옅어진다.
- 남은 차이: 웹의 선반 색은 구간마다 청록·초록으로 바뀌지만 UE는 파란색으로 고정이다. 웹은 재생 중에도 관객 머리 윤곽이 보이지만 UE 관객은 거의 검다. 일반 장면 인스턴스 `I_Mesh_98`의 인스턴스별 색은 적용하지 않았다.

## Claude Code에 요청

- 시어터 좌석 피커의 층별 지도와 행 이름, `theater.ue.json`과 맵을 베뉴 선택에 연결한다.
- OPEN PIT의 뮤지컬 조명과 OP SEATING의 공연 조명을 구분하고 프로파일과 팔로우스폿 역할을 지원한다. 지금 빔은 재생 상태의 한 순간을 고정 배치한 것이라 곡 시점마다 같다.
- 관객 셰이더에 웹의 림·워시(`cu.uRimColor`, `cu.uWash`)를 넣는다.
- 객석등 페이드에서 스폿 외에 원본의 점광원·사각광원도 직접 구동할 수 있게 한다. 뮤지컬 무대 세트의 구간별 색과 빔 강도를 곡에 맞춰 구동한다.

## 재현

1. `npm.cmd run build -- --configLoader native` 뒤 이 폴더의 `export-seats.mjs`, `export-scene.mjs`, `export-crowd.mjs`, `export-rig.mjs`, `export-screens.mjs`를 순서대로 실행한다.
2. `ue5/scripts/venues/Theater/`의 `import_scene.py`, `convert_materials.py`, `fix_collision.py`, `assemble_map.py`, `create_crowd.py`, `create_show.py`, `create_screens.py`를 차례로 UE 커맨드렛(`-run=pythonscript`)에서 실행한다.
