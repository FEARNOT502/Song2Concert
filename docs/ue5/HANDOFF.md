# Song2Concert UE5 첫 세션 인계

2026-11-23 (KST) · Windows 로컬 PowerShell

전체 Song2Concert를 Windows 앱으로 이식한다. 그래픽 현실감이 우선이며 목표 장비는 i7-8700, RTX 2070 8GB, 2560×1440에서 60fps 이상이다. 첫 시제품은 도쿄 돔 일반 모드의 객석에서 실제 FLAC/WAV를 기존 도쿄 돔 음향으로 재생하고 재생 위치에 맞춰 조명을 동기화한다. 이번 세션 이후 구현·통합·검증은 Claude Code가 주도한다.

## 기준 SHA와 작업 위치

| 항목 | 값 |
| --- | --- |
| 원격 | `https://github.com/FEARNOT502/Song2Concert.git` |
| 웹 기준선에 사용한 `main` SHA | `63d5f3af3262ee9eeabd06043723afb6bbffe5c6` |
| KSPO 수정이 반영된 현재 `main` SHA | `01a10b9095a0d21d5523ba6adabbf3c18165f9c4` |
| 로컬 브랜치 | `codex/ue5-first-session` |
| 워크트리 | `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session` |
| 원본 로컬 브랜치 | `claude/beautiful-hopper-35idcn` |

`git fetch origin main`과 `git ls-remote --exit-code origin refs/heads/main`으로 원격을 확인했다. 원본 작업 트리에서 추적 중인 변경은 없었고, 추적되지 않은 파일 47개의 상태 목록이 전후에 일치했다. 그중 `UE5_PORTING_PLAN.ko.md`를 읽었다. 기준 트리와 상위 경로에서 적용할 `AGENTS.md`는 찾지 못했다. 원본 Git의 `.git/info/exclude`에 두 로컬 워크트리 경로를 추가했다. 이 UE 워크트리의 변경은 로컬에 남겼다.

```powershell
Set-Location 'C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session'
git rev-parse HEAD
git branch --show-current
git status --short --branch
```

## 도구 확인

| 항목 | 확인 결과 |
| --- | --- |
| Windows / PowerShell | 23H2 `22631.6199` / `7.6.9` |
| CPU / GPU | i7-8700 @ 3.20 GHz / GeForce RTX 2070, 8192 MiB, 드라이버 `596.36` |
| Git | `2.52.0.windows.1`, `C:\Program Files\Git\cmd\git.exe` |
| Node / npm | `24.12.0` / `11.6.2`, `C:\Program Files\nodejs` |
| 브라우저 / Playwright | 로컬 Google Chrome `157.0.8103.79`, Playwright `1.60.0`, Chromium 캐시 확인 |
| Visual Studio | Build Tools 2022 `17.14.33` (`17.14.37314.3`), MSBuild `17.14.40.60911` |
| MSVC C++ x64 | `Microsoft.VisualStudio.Component.VC.Tools.x86.x64` 설치 확인. `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64\cl.exe`, 파일 버전 `19.44.35227.0` |
| Windows SDK x64 | `10.0.22621.0`, `10.0.26100.0`에서 `Windows.h`, `kernel32.lib`, `rc.exe` 확인. 루트 `C:\Program Files (x86)\Windows Kits\10` |
| Epic Games Launcher | WinGet 패키지 `1.3.210.0` 설치 성공. 설치 파일 `20.3.3`에서 실행 중 `20.3.10`으로 자동 업데이트. `C:\Program Files\Epic Games\Launcher\Portal\Binaries\Win64\EpicGamesLauncher.exe` |
| UE5 | 설치 완료. 루트 `C:\Program Files\Epic Games\UE_5.8`, `Build.version` 기준 **5.8.4**, Changelist `58902052`, CompatibleChangelist `55116800`, Branch `++UE5+Release-5.8`. 런처 패키지(promoted build), Python 3.11.8 내장 |

설치 중 C: 여유 공간이 25GB까지 줄어 사용자가 정리했다(이후 약 110GB). 엔진 설치본은 약 30GB이며, 패키징 1회 아카이브가 약 0.9GB, `ue5/DerivedDataCache`와 `Saved`가 추가로 쌓인다. C:는 Crucial MX500 SSD, D:는 HDD다.

자동 설치 시도 중 `Unreal Engine → 라이브러리`에 엔진 버전이 없었고 Launcher 로그에 `WaitingForBuildsAndItemFiles`, `Loaded 0 item files`, `found 0 entitled apps`가 남았다. 이후 사용자가 런처에서 다운로드를 시작했다고 확인했다. [Epic 포럼의 같은 Launcher 증상](https://forums.unrealengine.com/t/epic-games-launcher-unreal-engine-catalog-empty-install-engine-and-do-nothing/2859825)

Win64 Development 패키징에 `Engine\Build\Build.version`, `Engine\Binaries\Win64\UnrealEditor-Cmd.exe`, `Engine\Build\BatchFiles\RunUAT.bat`가 필요하다. 런처가 설치 완료를 표시하면 실제 버전과 기존 MSVC·SDK 조합을 Turnkey로 확인한다. [Epic UE 설치 문서](https://dev.epicgames.com/documentation/unreal-engine/install-unreal-engine)

```powershell
winget.exe install --id EpicGames.EpicGamesLauncher --exact --source winget --silent --disable-interactivity
```

## 웹 빌드와 검증

| 명령 | 최종 결과 |
| --- | --- |
| `npm.cmd ci` | 통과, 165개 패키지 설치. npm 감사 보고는 8건(낮음 1, 중간 2, 높음 5) |
| `npm.cmd run build` | 통과, Vite `6.4.2`, 251개 모듈, `dist/index.html`. Browserslist 데이터와 청크 크기 경고 출력 |
| `npm.cmd run verify` | 통과. `acoustics`, `ir`, `fade`, `live`, 브라우저 `audio` 스모크 모두 종료 코드 0 |
| `npm.cmd run verify:gym-seats` | 통과. KSPO 1층 12–22열 3,770석, 2층 7,587석 좌표 대응. 누락·초과·타 구역 대응 0 |

초기 격리 실행에서 `npm ci`는 npm 레지스트리 요청이 `EACCES`로 실패했고, `build`와 `verify:audio`는 Vite/esbuild가 상위 디렉터리를 읽을 수 없어 `vite.config.js`를 해석하지 못했다. 동일 SHA에서 일반 Windows 권한으로 재실행해 통과했다. 최종 실행에서 코드 검증 실패는 없었다. 도쿄 돔 스모크는 4채널 IR 5.00초, worklet 4개, NaN 0을 보고했다. 별도 IR 검증의 중역 RT60은 3.72초(모델 3.63초)였다. 브라우저 스모크는 테스트 신호를 사용한다.

```powershell
npm.cmd ci
npm.cmd run build
npm.cmd run verify
npm.cmd run verify:gym-seats
```

## 도쿄 돔 일반 모드 웹 기준선

### 기준 객석과 재현 명령

도쿄 돔 `GENERAL` 모드에서 무대를 바라보는 1층 `A25` 블록 6열 4번을 사용한다. 진입 직후 시점을 유지하고 `W → D → S → A`를 각각 2초씩 누른다. 마우스 드래그와 Shift는 사용하지 않는다. 장면을 더블 클릭하면 시작 위치와 시선으로 돌아간다.

```powershell
node docs/ue5/measure-web-baseline.mjs --headed
```

이 스크립트는 `dist`를 로컬 `127.0.0.1:5180`에 제공한다. `?debug`로 실제 UI를 조작하고, 유휴 5초와 이동 약 8초의 프레임을 세며, `.ue5-local/web-baseline/results.json`과 `a25-row6-seat4.png`를 남긴다. 헤드리스 캡처는 도쿄 돔 진입 전에 지연되어 일반 Chrome 창에서 측정했다.

```powershell
npm.cmd run preview -- --host 127.0.0.1 --port 5180 --strictPort
```

수동으로는 `http://127.0.0.1:5180/Song2Concert/?debug`에서 `Venue → Dome → GENERAL → A25 → 6 → 4 → ENTER` 순서로 진입한다. 화면의 `Scene effects`를 켜고 `Stick`을 선택한다. 개발자 도구의 `window.__stage.stats()`에는 그린 프레임 수와 보행 좌표가 포함된다.

### 실제 관찰값

Chrome `157.0.8103.79`에서 ANGLE Direct3D 11 어댑터가 `NVIDIA GeForce RTX 2070`으로 보고됐다. 일반 모드에서 파일을 불러오지 않은 상태로 1회 캡처했다. 브라우저 페이지 오류와 도쿄 돔 좌석 로드 경고는 0건이었다.

| 항목 | 관찰값 |
| --- | --- |
| 뷰포트 및 캔버스 | `2560×1440 → 2560×1440`, 기기 DPR·렌더 DPR·씬 DPR 모두 `1.00` |
| 렌더 옵션 | `high`, effects `on`, 자동 해상도 표시 `1.00`, 오디오 strain `0`, `heavy=yes`, 기본 Stick |
| 좌석 중심 / 카메라 / 무대 타깃 | `(-0.02, 2.003, 138.06)` / `(-0.018, 3.203, 138.180)` / `(0, 9.913, 28)` m. 수직 FOV `59°` |
| `ENTER` → 로딩 종료 및 기준 좌석 확인 | 41,211ms |
| 그린 프레임 수 차이로 구한 FPS | 유휴 0.83fps, 이동 0.99fps |
| 유휴 캡처 순간의 `?debug` | FPS 표시 `0`, GPU `1980.1ms`, CPU `998.0ms` |
| 마지막 이동 직후 `?debug` | FPS 표시 `0`, GPU `90.8ms`, CPU `574.0ms`. HUD는 500ms마다 갱신하며 원시 스냅샷 CPU는 `545.78ms` |
| `walker` 발 위치 | 시작 `(-0.02, 1.60, 138.18)` → W `(-0.02, 1.87, 137.54)` → D `(0.62, 1.87, 137.54)` → S `(0.62, 2.00, 138.18)` → A `(-0.02, 2.00, 138.18)` m |

이 캡처에서 QHD 60fps 목표에 미달했다. GPU 시간이 이동 중 64.0ms까지 크게 변했으므로 같은 환경에서 충분히 예열한 반복 측정으로 수치를 재확인한다. 실제 음원 재생, 조명 동기화, p95/p99, VRAM, 별도 콜드·웜 및 첫 이동 지연은 미측정이다.

### 후속 측정 재현

1. 실제 FLAC과 WAV는 `File`로 하나씩 불러 재생한다. 같은 음량, Wet 비율, Live 모드와 곡 시작 위치를 기록한다. 각 형식에서 도쿄 돔 잔향을 들으며 일시정지, 재개, 탐색을 각각 반복하고 조명이 재생 위치와 다시 맞는지 확인한다.
2. 물리 디스플레이를 QHD로 설정하고 브라우저를 전체 화면으로 띄운다. `?debug`에서 `canvas`, `dpr`, `scene dpr`, `scale`, `effects`를 확인한다. 같은 곡 구간에서 기준 좌석으로 돌아가 위 이동을 반복하며 60초씩 3회를 캡처한다. PresentMon 또는 Chrome Performance 기록으로 평균 FPS와 p95/p99 프레임 간격을 구하고, 전용 GPU 메모리와 들리는 끊김 횟수를 함께 적는다. `?debug`의 `cpu ms`는 렌더 작업 시간의 이동평균이다.
3. 브라우저를 새 프로필로 시작하는 콜드 실행과 같은 프로필에서 재진입하는 웜 실행을 나눈다. 탐색 → 기본 장면 조작 가능, `ENTER` → 도쿄 돔 조작 가능, 첫 `W` → 첫 위치 변경 시간을 따로 기록한다.

## UE 패키징과 좌석 임포트

2026-11-23 21:23–21:42 KST, Windows PowerShell 5.1, 워크트리 루트에서 실행했다.

| 항목 | 상태 |
| --- | --- |
| Win64 SDK 검증 | 통과. Turnkey `Status=Valid`, SDK `10.0.22621.0`(허용 `10.0.19041.0`–`10.9.99999.0`), ExitCode 0 |
| 최소 `ue5/` 프로젝트 | 생성. Blueprint 전용 Blank, 시작 맵 `/Game/Maps/Start` |
| Development 패키징 | 통과. BuildCookRun 338.7초, 쿡 501개 패키지, 0 error / 0 warning, ExitCode 0 |
| 패키징 앱 실행 | 통과. 시작 맵 로드, D3D12 SM6 / RTX 2070, 창 닫기 후 게임·부트스트랩 모두 종료 코드 0 |
| GLB 스크립트 임포트 및 대조 | 통과. 크기·축·바닥 피벗·재질 슬롯·정점 컬러 모두 원본과 일치(아래) |

### 프로젝트 생성

엔진의 `Templates\TP_Blank`를 Blueprint 프로젝트로 만들 때와 같이 구성했다. C++ 모듈은 없다. `Config/DefaultEngine.ini`와 `DefaultInput.ini`, `DefaultEditor.ini`는 템플릿 그대로이고 다음만 바꾸거나 더했다.

- `GameDefaultMap`, `EditorStartupMap` → `/Game/Maps/Start.Start` (템플릿은 `/Engine/Maps/Templates/OpenWorld`)
- `HardwareTargetingSettings` Desktop / Maximum. 템플릿 기본값인 DX12, SM6, 가상 섀도 맵, 정적 조명 끔을 유지
- `DefaultGame.ini`: `ProjectName`, 새 `ProjectID`, `BuildConfiguration=PPBC_Development`, `+MapsToCook=/Game/Maps/Start`
- `Song2Concert.uproject`: `EngineAssociation` `5.8`. `ModelingToolsEditorMode`(템플릿 기본), `PythonScriptPlugin`, `GeometryScripting`을 모두 Editor 대상에만 켬

시작 맵은 `ue5/scripts/create_start_map.py`가 헤드리스 에디터에서 만든다. 바닥 평면, 해(대기 태양광), 실시간 캡처 SkyLight, SkyAtmosphere, PlayerStart와 기본 폰 정면 8m의 `Song2Concert UE5 Start` 글자가 들어간다. 67초 걸렸고 0 error / 0 warning으로 끝났다. 결과는 `ue5/Content/Maps/Start.umap`(19,570바이트)이다.

```powershell
$ueRoot = 'C:\Program Files\Epic Games\UE_5.8'
$editorCmd = Join-Path $ueRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$project = (Resolve-Path '.\ue5\Song2Concert.uproject').Path
& $editorCmd $project -run=pythonscript "-script=$((Resolve-Path .\ue5\scripts\create_start_map.py).Path)" -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
```

`unreal.log` 출력은 `-FullStdOutLogOutput`가 있어야 표준 출력에 나온다.

### SDK 검증과 패키징

```powershell
& .\ue5\scripts\Package-Win64.ps1 -EngineRoot $ueRoot -VerifySdkOnly
& .\ue5\scripts\Package-Win64.ps1 -EngineRoot $ueRoot
```

| 결과 | 값 |
| --- | --- |
| 실행 ID | `20261123-212453-673-32400` |
| 실행 파일 | `.ue5-local\packages\20261123-212453-673-32400\Windows\Song2Concert.exe` (171,520바이트 부트스트랩) |
| 실제 게임 프로세스 | 같은 폴더의 `Engine\Binaries\Win64\UnrealGame.exe`. 콘텐츠 전용 프로젝트라 엔진의 사전 빌드 `UnrealGame`을 쓴다 |
| 아카이브 | 60개 파일, 약 899MB |
| UAT 로그 | `.ue5-local\logs\20261123-212453-673-32400\verify-sdk.log`, `build-cook-run.log` |
| 단계별 시간 | 쿡 265.9초(첫 셰이더 컴파일 포함), 스테이지 55.8초, 아카이브 16.0초 |

### 패키징 앱 실행

`ue5/scripts/Run-Packaged.ps1`은 가장 최근 아카이브의 `Song2Concert.exe`를 `-windowed -ResX=1280 -ResY=720 -ExecCmds="HighResShot 1"`로 실행한다. 지정한 시간을 기다린 뒤 게임 창 내용만 캡처하고 창 닫기로 정상 종료를 요청한다. 로그, 엔진 스크린샷과 창 캡처는 `.ue5-local\runs\<시각>\`에 복사한다.

```powershell
& .\ue5\scripts\Run-Packaged.ps1 -Seconds 20
```

최종 실행(`.ue5-local\runs\20261123-213442\`)의 로그 요지는 다음과 같다.

```text
LogD3D12RHI: Found D3D12 adapter 0: NVIDIA GeForce RTX 2070 ... 8006MB of dedicated video memory
LogRHI: RHI D3D12 with Feature Level SM6 is supported and will be used.
LogLoad: LoadMap: /Game/Maps/Start?Name=Player
LogLoad: Took 0.153422 seconds to LoadMap(/Game/Maps/Start)
LogWindows: FPlatformMisc::RequestExit(0, UGameEngine::Tick.ViewportClosed)
Log file closed, 11/23/26 21:35:08
```

창 닫기 요청 후 6.2초 만에 종료했고 게임과 부트스트랩의 종료 코드는 모두 0이었다. 로그의 `Error:` 줄은 0건이다. `printwindow.png`와 `engine-HighresScreenshot00001.png`에서 하늘, 바닥과 표시 글자를 확인했다. 패키지 내부 원본 로그는 `...\Windows\Song2Concert\Saved\Logs\Song2Concert.log`에 있다.

시행착오와 관찰 사항은 다음과 같다.

- `-log`를 붙이면 로그 콘솔이 게임 프로세스의 주 창이 된다. 첫 실행에서 이 콘솔을 닫아 종료 코드가 `0xC000013A`였다. Development 패키지는 `-log` 없이도 로그 파일을 쓰므로 스크립트에서 뺐다.
- 화면 영역을 복사하는 캡처는 게임 창이 가려져 있으면 다른 화면을 찍는다. 그래서 `PrintWindow`로 게임 창 내용만 캡처하도록 바꾸고 잘못 찍힌 파일은 지웠다.
- 세 번째 실행에서는 창을 닫은 뒤 `Slate User Destroyed` 이후 20초 안에 끝나지 않아 강제 종료했다. 같은 빌드의 다음 실행은 6.2초 만에 정상 종료했다. 종료 지연이 반복되는지 지켜본다.
- 시작 시 PSO 사전 캐시 누락(`PSOPrecacheState: Missed`) 약 100건과 오디오 장치 96kHz ↔ 엔진 48kHz 변환 경고가 있다. 실제 장면에서는 PSO 캐시 수집과 오디오 샘플레이트를 정해야 한다.

### 좌석 GLB 임포트와 대조

`ue5/scripts/import_tokyo_dome_general_seat.py`는 `public/assets/tokyo-dome-general-seat.glb`(SHA-256 `1B20B88A…9266B`, 변경 없음)를 `AssetImportTask`로 가져온다. 이 경로는 Interchange glTF 번역기를 쓰며 결과는 `/Game/Porting/TokyoDome/tokyo-dome-general-seat/`에 저장된다. 같은 스크립트가 GLB 바이너리를 직접 읽어 원본 값을 구한다. UE 쪽 값은 Geometry Script로 소스 모델과 렌더 데이터를 읽어 대조한다. 결과는 `.ue5-local\import\tokyo-dome-general-seat.json`에 남긴다. 최종 실행은 0 error / 0 warning, ExitCode 0이었다(`.ue5-local\logs\import-seat-20261123-214213.log`).

```powershell
& $editorCmd $project -run=pythonscript "-script=$((Resolve-Path .\ue5\scripts\import_tokyo_dome_general_seat.py).Path)" -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
```

| 항목 | 원본 GLB | UE 임포트 결과 |
| --- | --- | --- |
| 생성 에셋 | 노드·메시·재질 각 1 | Interchange가 `StaticMeshes/tokyo-dome-general-seat`, `Materials/stand-seat` 2개를 만든다. 스크립트가 `/Game/Porting/Materials/M_VertexColorPBR`과 `MI_TokyoDomeGeneralSeat`을 더한다 |
| 정점 / 삼각형 | 168 / 92 | LOD0 렌더 168 / 92, 소스 모델 168 / 92 |
| 최솟값 | `(-0.20350, 0, -0.24454)` m | `(-20.35, -24.454, 0.0)` cm |
| 최댓값 | `(0.21600, 0.85800, 0.20750)` m | `(21.60, 20.75, 85.80)` cm |
| 크기 | 폭 0.4195 · 높이 0.8580 · 깊이 0.4520 m | X 41.95 · Z 85.80 · Y 45.20 cm |
| 바닥 피벗 | 원점, 바닥 `Y=0` | 원점에 두면 바닥 `Z=0.0cm` |
| 좌석 정면 | `+Z` (등받이 상단이 `-Z`) | `+Y` |
| 재질 슬롯 | `stand-seat` 1개, 양면, metallic 0, roughness 0.55 | 슬롯 `stand-seat` 1개. Interchange는 `MI_Default_Opaque_DS`(양면, `MetallicFactor` 0, `RoughnessFactor` 0.55)를 만들지만 정점 컬러를 쓰지 않아 흰색으로 렌더된다(아래 렌더 비교). 그래서 슬롯에 `MI_TokyoDomeGeneralSeat`(부모 `M_VertexColorPBR`, 양면, `Metallic` 0, `Roughness` 0.55, `BaseColorFactor` (1,1,1,1))를 지정한다 |
| 정점 컬러 | `COLOR_0` 선형 float, 6색 | 소스 모델 168개·6색, 최대 오차 1.5×10⁻⁸. 렌더 데이터 168개·6색, 최대 오차 0.0019(8비트 sRGB 양자화) |

축 변환은 UE `(X, Y, Z)` = glTF `(X, Z, Y)` × 100이다. 축을 맞바꾸는 변환과 오른손→왼손 좌표계 전환이 서로 상쇄되므로 좌우 반전은 없다. X의 비대칭(−20.35 / +21.60)도 같은 부호로 유지됐다. UE 관례상 액터 정면은 `+X`이므로 좌석을 무대 쪽으로 돌릴 때 메시 정면 `+Y`를 기준으로 Yaw −90°를 더한다. 웹 `dome-seats.js`의 좌석 변환은 UE에서 위치 = 웹 `(x, z, y)`×100 cm, Yaw = −`degrees(s.yaw)`가 된다. 웹은 +Y축으로 회전하고 로컬 정면이 +Z이기 때문이다. 아래 렌더 비교에서 이 식을 확인했다.

`has_vertex_colors`는 `-run=pythonscript`에서 `StaticMeshEditorSubsystem`이 만들어지지 않는다. 사용 중단된 `EditorStaticMeshLibrary` 래퍼는 이때 `False`를 돌려줘서, 렌더 데이터를 직접 읽는 방식으로 바꿨다. 렌더 데이터는 8비트 `FColor`라 허용 오차로 비교한다. glTF 기본 재질의 `MF_BaseColor` 함수 에셋에 `VertexColor` 문자열이 있었다. 그러나 BaseColor 버퍼로 확인해 보니 Interchange 재질은 정점 컬러를 곱하지 않았다.

같은 커맨드렛 세션에서 에셋 폴더를 지우고 같은 경로로 다시 임포트하면 `Error opening file` 링커 경고가 난다. 그래서 스크립트는 `replace_existing`으로 덮어쓴다. 맵 스크립트도 기존 맵을 지우고 다시 만들면 `new_level`이 실패한다. 그래서 기존 맵을 불러와 배치된 액터를 지우고 다시 채운다.

### 좌석 렌더 비교 (UE ↔ 웹)

같은 좌석 3개, 축 표시 큐브와 카메라를 UE와 웹에 똑같이 놓고 렌더했다. 좌석의 웹 좌표는 `(±0.7 또는 0, 0, 0)`, yaw는 0·90°·180°다. 빨간 큐브는 웹 +X, 파란 큐브는 웹 +Z에 둔다. 카메라는 웹 `(1.2, 1.4, 2.6)`에서 `(0, 0.4, 0)`을 보고 수직 FOV는 59°다. UE에서는 `(120, 260, 140)` cm, Pitch −19.25°, Yaw −114.78°, 수평 FOV 90.3°가 된다. 해상도는 1280×720이다.

| 단계 | 명령 | 결과 |
| --- | --- | --- |
| UE 시험 맵 | `create_seat_test_map.py` (커맨드렛) | `/Game/Dev/SeatTest`. 쿡 대상이 아니다 |
| UE 캡처 | `ue5/scripts/Capture-EditorGame.ps1`. 에디터 바이너리를 `-game`으로 실행 | `ue-lit.png`, `ue-basecolor.png`(`r.BufferVisualizationTarget BaseColor`, `ShowFlag.VisualizeBuffer 1`) |
| 웹 기준 | `node docs/ue5/render-seat-reference.mjs` | three r185 `GLTFLoader` 재질 그대로(`MeshStandardMaterial`, vertexColors, roughness 0.55, 양면). `web-lit.png`, 조명 없는 `web-basecolor.png` |
| 비교 | `python -I docs/ue5/compare_seat_renders.py` | 실루엣 IoU **0.978**(차이는 가장자리 1px 안티앨리어싱뿐). 공유 픽셀 색 차이 최대 채널 기준 중앙값 3, p95 7(0–255). UE 기본색과 GLB `COLOR_0`의 sRGB 변환값 차이 중앙값 3, p95 7 |

```powershell
$ueRoot = 'C:\Program Files\Epic Games\UE_5.8'
& $editorCmd $project -run=pythonscript "-script=$((Resolve-Path .\ue5\scripts\create_seat_test_map.py).Path)" -unattended -nop4 -nosplash
$out = "$PWD\.ue5-local\captures\seat-compare"
& .\ue5\scripts\Capture-EditorGame.ps1 -EngineRoot $ueRoot -Map /Game/Dev/SeatTest -Name ue-basecolor -OutDir $out -ExecCmds 'r.BufferVisualizationTarget BaseColor,ShowFlag.VisualizeBuffer 1'
& .\ue5\scripts\Capture-EditorGame.ps1 -EngineRoot $ueRoot -Map /Game/Dev/SeatTest -Name ue-lit -OutDir $out -Seconds 35
node docs/ue5/render-seat-reference.mjs
python -I docs/ue5/compare_seat_renders.py
```

결과는 다음과 같다.

- **방향과 반전:** 웹 수식으로 놓은 세 좌석의 등받이, 팔걸이, 좌판 윤곽이 픽셀 단위로 겹친다(`silhouette-overlay.png`). 축 변환에 좌우 반전이 없고, Yaw = −웹 yaw 식이 맞다.
- **처음 렌더:** Interchange 기본 재질 그대로 렌더하면 BaseColor 버퍼에서 세 좌석이 모두 흰색이었다. 마스터 재질 `M_VertexColorPBR`(BaseColor = VertexColor × `BaseColorFactor`)로 바꾼 뒤 웹과 같은 파란색 6톤이 나왔다. 임포트 스크립트가 이 재질을 자동으로 지정하므로 다시 임포트해도 유지된다.
- **조명 화면:** `ue-lit.png`와 `web-lit.png`는 참고용이다. 웹 쪽 조명은 시험용 반구광과 방향광이고 앱의 실제 도쿄 돔 조명과 후처리가 아니라서 밝기를 맞추는 대상이 아니다. UE 쪽은 SkyAtmosphere, 해, Lumen과 자동 노출을 쓴다.
- **검은 화면:** 첫 조명 캡처 1회는 검은 화면이었다. 같은 조건의 재실행은 정상이었다. 첫 실행의 셰이더 준비가 원인으로 보이며, 캡처 대기 시간을 35초로 두었다.

산출물은 `.ue5-local\captures\seat-compare\`에 있다.

### 도쿄 돔 일반석 배치

웹의 일반석 계산(`stands.js`의 `buildStands` → `dome-seats.js`의 `buildDomeSeatMeshes`)은 UE로 다시 구현하지 않았다. 대신 실제 앱이 렌더하는 인스턴스 행렬을 내보내 그대로 옮겼다. 열 간격에 맞춘 X 스케일과 깊이 스케일까지 웹과 같다.

1. `node docs/ue5/export-dome-seats.mjs --headed`: `dist`를 `127.0.0.1:5181`로 띄우고 `?debug`에서 `Dome → GENERAL → A25 → 6 → 4 → ENTER`로 들어간다. `Tokyo Dome GLB seating` 그룹의 각 인스턴스에 대해 `mesh.matrixWorld × instanceMatrix`를 `[x, y, z, yaw, sx, sy, sz]`로 `.ue5-local\export\dome-general-seats.json`에 쓴다. 일반석은 LOD 0(가까운 GLB)을 쓴다. 같은 실행에서 근거리 좌석만 흰색으로 그린 `web-mask.png`(2560×1440)와 카메라 값도 남긴다. 86초 걸렸고 페이지 오류는 0건이었다.
2. `create_dome_general_seats.py`(커맨드렛): `/Game/Dev/DomeSeats`에 `StaticMeshActor` 호스트와 HISM `GeneralSeats` 1개를 만든다. 변환은 위치 `(x, z, y)`×100, Yaw −웹 yaw, 스케일 `(sx, sz, sy)`다. 같은 카메라(`A25_Row6_Seat4_Camera`)도 둔다. 17초 걸렸고 0 error / 0 warning이다. 맵은 5.4MB다.
3. `Capture-EditorGame.ps1`로 `ue-basecolor.png`와 `ue-lit.png`를 찍고 `python -I docs/ue5/compare_dome_seat_masks.py`로 비교한다.

| 항목 | 값 |
| --- | --- |
| 내보낸 인스턴스 | 일반석 **39,177**(`seatCounts.general`과 같음), 발코니 1,488, 박스 벤치 18·캐비닛 18 |
| UE 인스턴스 | HISM 39,177. 내보낸 수와 다르면 스크립트가 실패한다 |
| 좌석 범위(웹 m) | x −99.08…99.08, y 0.643…35.4, z −14.96…180.4. 최대 기울기 0°(Yaw만 있음) |
| 스케일 | sx 0.870…1.000, sy·sz 1 |
| 카메라 | 웹 eye `(-0.0179, 3.203, 138.180)`, 수직 FOV 59°, 16:9 → UE `(-1.79, 13818.0, 320.3)` cm, Pitch 3.49°, Yaw −89.99°, 수평 FOV 90.33° |
| 실루엣 IoU | 전체 **0.954**, 근거리 열(y≥500px) **0.997**, 먼 스탠드(y<500px) 0.808. ±3px 이동 탐색의 최적값은 (0, 0)이라 위치 어긋남은 없다 |

먼 스탠드의 IoU가 낮은 것은 좌석이 1px보다 작게 그려지는 거리에서 웹(2560×1440 → 1280×720 축소)과 UE(1280×720, Nanite·TSR)의 래스터화가 달라서다. 겹친 이미지(`mask-overlay.png`)에서도 차이는 블록 가장자리 1px에 흩어져 있다.

처음 UE 렌더에서는 좌석이 기본 재질(회색)로 나왔다. 로그 원문은 `missing usage flag InstancedStaticMeshes`, `missing usage flag Nanite`다. Interchange가 좌석 메시를 **Nanite 활성**으로 만들고 배치는 HISM이므로, `M_VertexColorPBR`에 `used_with_instanced_static_meshes`와 `used_with_nanite`를 켰다. 임포트 스크립트가 이 플래그를 확인해 저장하고, 보고 JSON에 `nanite_enabled: true`를 남긴다. 수정 후 `ue-lit.png`에서 좌석이 파랗게 렌더됐다.

참고로 좌석만 있는 이 장면은 1280×720 에디터 `-game`에서 GPU 4.07ms, Draws 55를 기록했다(`stat unit`). 돔 구조와 조명이 없는 값이라 성능 목표의 근거로 쓰지 않는다.

### 도쿄 돔 전체 장면 이식

일반석과 같은 방식으로, 웹 앱이 A25 6열 4번에서 실제로 그리는 장면 전체를 내보내 UE에 다시 조립했다. 웹 장면 코드(`dome.js`, `stands.js`, `concert-production.js` 등)는 UE로 다시 구현하지 않았다. 웹 장면의 구성은 `node docs/ue5/probe-dome-scene.mjs`로 조사했다. 보이는 것만 약 468만 삼각형이고, 메시 895개 중 InstancedMesh가 694개(인스턴스 70,064)다. 재질은 MeshStandard 850, MeshPhysical 24, MeshBasic 21, Shader 5개다. 스포트라이트 9개와 Points 2개가 있다.

| 단계 | 명령 | 결과 |
| --- | --- | --- |
| 1. 내보내기 | `node docs/ue5/export-dome-venue.mjs --headed` (120초) | 일반 메시 201개를 월드 좌표로 구워 `structure.glb`(81MB, 약 99만 삼각형, 텍스처 포함)에 담았다. 인스턴스 원형 329개는 `instanced.glb`(8.4MB)에, 인스턴스 30,887개(약 310만 삼각형)의 월드 변환과 메시별 재질 정보, 조명 9개는 `venue.json`(1.4MB)에 담았다. three `GLTFExporter`는 esbuild로 번들해 페이지에 넣었다. 거울 행렬 메시는 삼각형 감기 방향을 뒤집었다. `DataTexture`는 같은 픽셀의 캔버스로 바꿨다 |
| 2. 임포트 | `import_dome_venue.py` (약 90초) | Interchange로 StaticMesh 530개(이름 일치, 누락·초과 0), Texture2D 24개, Interchange MI 190개를 만들었다. 메시는 모두 Nanite 활성 |
| 3. 재질 | `convert_dome_materials.py` (약 40–90초, 반복 실행해도 결과 동일) | 프로젝트 마스터 `M_S2C_Lit`, `M_S2C_Translucent`(Surface ForwardShading), `M_S2C_Unlit`를 만들고 슬롯 533개에 MI 150개를 지정했다. 내역은 불투명 504, 반투명 5(이 메시는 Nanite 끔), Unlit 21, 꺼진 LED 화면 3이다. 효과 메시 2개는 제외했다 |
| 4. 맵 | `create_dome_venue_map.py` (약 5초) | `/Game/Maps/TokyoDomeGeneral`: 구조물 액터 200개, HISM 275개(30,763 인스턴스), 단일 액터 53개, 일반석 HISM 39,177, 하우스 스폿 9, A25 카메라. 0 error / 0 warning |

**변환 규칙.** 위치는 웹 `(x, y, z)` m → UE `(x, z, y)`×100 cm다. 쿼터니언은 `(x, y, z, w)` → `(−x, −z, −y, w)`이고, 이 식은 앞서 확인한 "Yaw = −웹 yaw"와 같은 결과를 낸다. 스케일은 `(sx, sy, sz)` → `(sx, sz, sy)`다. 스포트라이트는 three.js의 물리 단위(칸델라)를 그대로 쓴다. 바깥 원뿔은 `angle`(반각), 안쪽 원뿔은 바깥 × (1 − penumbra), 감쇠 반경은 `distance`×100으로 옮겼다. 색은 선형값을 sRGB `FColor`로 바꿔 넣었다.

**재질을 프로젝트 마스터로 바꾼 이유.** Interchange의 glTF MI는 엔진 플러그인 소유라 고칠 수 없다. 이 MI들은 정점 컬러를 쓰지 않고, 부모 재질에 HISM용 InstancedStaticMeshes 사용 플래그가 없으며, glTF가 색을 0–1로 잘라 웹의 HDR 발광색(최대 1.98)을 잃는다. 그래서 색·roughness·metallic·발광은 웹 `venue.json`의 선형값을 쓰고, 텍스처와 UV 오프셋·스케일만 Interchange MI에서 가져온다.

**도중에 고친 문제.**

- **텍스처 MI 6개 컴파일 실패:** 마스터의 UV 변환이 `VectorParameter` 기본 출력(RGB)에서 a 채널을 마스크로 뽑았는데, 기본 출력에는 a가 없었다. 채널 핀 R·G·B·A를 `AppendVector`로 붙이도록 고쳤다.
- **재실행 시 텍스처 소실:** 변환을 두 번째로 돌리면 슬롯의 원본이 이미 프로젝트 MI라서 텍스처를 놓쳤다(필드 잔디 텍스처가 사라짐). 두 종류의 MI에서 모두 텍스처를 읽게 했고, 쓰이지 않는 MI는 지운다. 임포트 → 변환 2회 연속 → 맵 순서로 다시 실행해 MI 150개, 삭제 0을 확인했다.

**웹과 비교.** `.ue5-local\captures\dome-venue\web-vs-ue.png`(위: 웹 기준선, 아래: UE)에서 같은 시점의 다음 항목이 맞았다: 지붕 가장자리, 무대와 스크린 3면, 라인어레이, 딜레이 타워, 외야 조명 띠, 1·2층 스탠드와 발코니, 필드 의자와 잔디·고무 바닥, FOH 부스와 모니터 화면, 앞열 좌석. 에디터 `-game` 1280×720에서 GPU 5.78ms, VRAM 1.43GB였다. 조명과 관객이 없는 값이다.

**패키징 실행.** 게임 시작 맵을 `TokyoDomeGeneral`로 바꾸고 다시 패키징했다(`20261123-224357-526-8716`). BuildCookRun은 146.6초, 쿡은 1,211개 패키지에 0 error / 0 warning, ExitCode 0이었다. 실행 파일은 `.ue5-local\packages\20261123-224357-526-8716\Windows\Song2Concert.exe`다. `Run-Packaged.ps1 -Seconds 45 -ResX 2560 -ResY 1440 -ExecCmds 'stat unit'`로 실행했고(`.ue5-local\runs\20261123-224643\`) 결과는 다음과 같다.

- 맵 로드: `LoadMap: /Game/Maps/TokyoDomeGeneral`, 2.20초
- 성능(조명·관객 없음, QHD): `stat unit` Frame 10.73 ms, GPU 9.82 ms, Game 2.06 ms, Draw 10.44 ms, Draws 55, Prims 40.0K
- 해상도와 메모리: RenderRes 60.6%(1552×873, 엔진 기본 TSR 비율), VRAM 1.69 GB / 7.07 GB
- 종료: 창 닫기 후 4.5초, 게임·부트스트랩 모두 종료 코드 0. 로그 `Error:` 0건

`Run-Packaged.ps1`에 `-ExecCmds`(기본 `HighResShot 1`)를 추가했다.

**아직 옮기지 않은 것.**

| 항목 | 웹 | UE 계획 |
| --- | --- | --- |
| 관객 | 필드·스탠드 Points 45,679개(속성 `aLook`, `aZone`, `aPlace`)와 1,082개. 앞열 머리는 셰이더 인스턴스 `S_Mesh_133`(`iPos`, `iLook`) | 위치·속성을 내보내 인스턴스 사람 메시 또는 임포스터로 배치. 방식은 결정 필요 |
| 지붕 케이블 격자 | 막 셰이더(`membraneMaterial`) | 월드 좌표 절차형 지붕 재질(작업 D의 Subsurface 제안 참고) |
| LED 스크린 영상, 응원봉 | 렌더 타깃, Points | 미디어/렌더 타깃 재질, Niagara 또는 ISM(작업 E 참고) |
| 공연 조명·빔·헤이즈, 노출 | `LIGHT_SYNC_SPEC.md` | 재생 위치로 구동하는 조명 컨트롤러 |
| 인스턴스별 색(발광 원형 7종) | `instanceColor` | per-instance custom data |
| 접지 그림자 메시 | 가짜 그림자 셰이더 | UE 실제 그림자로 대체(이식하지 않음) |

위 표 가운데 관객, 지붕, 조명·빔·헤이즈, 응원봉은 아래 "관객·지붕·조명·음원 재생"에서 1차로 옮겼다. 남은 것은 스크린 영상, 인스턴스별 색, 장비 헤드의 팬·틸트 움직임이다.

## 관객·지붕·조명·음원 재생 (2026-11-23 밤)

### C++ 모듈

`ue5/`는 이제 C++ 프로젝트다(모듈 `Song2Concert`, 게임·에디터 타깃). 에디터 타깃 빌드에 필요한 .NET Framework 4.8.1 Developer Pack을 사용자 승인 후 winget으로 설치했다(`NETFXSDK\4.8.1`). 폴더별 담당은 다음과 같다.

| 폴더 | 담당 | 내용 |
| --- | --- | --- |
| `Private|Public/Audio/` | Codex(작업 F) | `US2CAudioSubsystem`: Win32 파일 대화상자, dr_flac/dr_wav 디코드(44.1–192 kHz), 48 kHz 재생, 도쿄 돔 신호 처리와 true-stereo 4채널 잔향, 렌더 스레드 샘플 시계, 22.05 kHz 분석용 PCM |
| `Private|Public/Analysis/` | Antigravity(작업 G) | `songmap.js` `analyzeSong`과 `waveformPeaks`의 C++20 이식, `US2CSongMapLibrary::AnalyzeSong` |
| `Private|Public/Show/` | Claude Code | `AS2CShowDirector`: 재생 위치 → 하우스·비트·킥·에너지·섹션 → 빔·실광·헤이즈·공용 머티리얼 파라미터 |
| `Public/S2CPlaybackTypes.h`, `Song2Concert.Build.cs`, `.uproject` | Claude Code | 공용 계약(`FS2CPlaybackState`)과 빌드 설정 |

Claude Code가 직접 실행한 자동화 테스트 `Automation RunTests Song2Concert`는 5개 모두 Success였다: `Analysis.SongMapVectors`, `Audio.Decode`, `Audio.Equalizer1kHz`, `Audio.PlaybackClock`, `Audio.TrueStereoImpulse`(`ue5/Saved/Logs/S2CAutomation-Claude.log`). Antigravity의 `docs/ue5/analysis/songmap_compare.exe`도 다시 실행해 6개 벡터 모두 PASS를 확인했다.

### 관객 45,678명

웹 도쿄 돔 관객은 `people.js` `silhouettes()`의 카메라를 향하는 평면 컷아웃이다(`iPos` = 위치·키, `iLook` = 그림 칸·상의 색·피부). UE에는 같은 자리에 웹의 3D 사람(`humanGeometry`)을 세웠다.

- `node docs/ue5/export-dome-crowd.mjs`: 장면의 `iPos`/`iLook`와 응원봉 Points(`aLook`)를 `crowd.json`으로, 사람 16종(머리 모양 4 × 선 자세 3[팔 내림·한 팔·두 팔] + 앉은 자세)을 `people.glb`로 내보낸다. 팔 자세는 웹 셰이더의 `armRot` 식을 정점에 적용했고, UV0.x에 몸 부위(상의·피부·머리·바지·신발)를 담았다.
- `create_dome_crowd.py`: Nanite HISM 16개, 인스턴스 데이터 7개(상의 RGB, 피부, 머리 RGB). `M_S2C_Person`이 웹 `personMaterial`의 부위 규칙(바지 = 상의 × .35 + .02, 신발 .02, `skinRamp`)으로 칠한다. 필드(cell 5, 9,294명)는 서 있고 스탠드(cell 4, 36,385명)는 앉아 있다(웹 cell 4는 허리 위 컷아웃이며 머리 높이 약 1.1 m). 모두 무대를 향하고, A25 6열 4번 자리는 비운다.

### 지붕 막

`create_dome_roof.py`가 웹 `membraneMaterial`(`dome.js`)과 `dome-roof.js`를 HLSL로 옮긴 `M_S2C_Roof`를 지붕 메시 `S_Mesh_98`에 지정한다. 8.5 m 격자 케이블, 처진 솔기, 클램프와 램프, 1.6 m 시차의 대각선 채광 슬롯, 네 모서리 삼각 패널, 직물 폭, 처짐 법선을 그린다. 웹 `aRho`는 지붕 평면 초타원식으로 다시 계산한다. 공연 반사광 `uBounce`(팔레트 a·b × (.02 + .037 energy + .012 kick) × show + 따뜻한 (.2, .16, .11) × (.03 + .85 house))도 넣었다. 정점 처짐(0.65 m)은 변위하지 않았다.

### 공연 조명 1차

`create_dome_show.py`가 맵의 `Show` 폴더에 리그를 놓고, `AS2CShowDirector`가 매 프레임 구동한다.

| 요소 | 구현 |
| --- | --- |
| 하우스 | 재생 중 목표 0, 정지 1, `house += (target − house) × min(1, 1.4 dt)`(`stage.js`) |
| 박자·섹션 | 곡 맵이 있으면 비트·마디 첫 박·킥(이전 인덱스 +1이고 0.12초 이내일 때만)·비트 에너지·섹션 light. 곡 맵은 로드 후 백그라운드 스레드에서 분석. 없으면 웹 폴백(120 BPM, verse 8·pre 4·chorus 8·break 4 마디 순환) |
| 빔 216개 | 장비 렌즈 위치(빔 31, 스폿 23, 워시 147, PAR 17, 4층 난간 18)의 원뿔 ISM. 섹션별 목표(chorus 4박 원, pre 팬 확장, verse 낮은 스윕, break 상향, 4층 빔은 `dome-stand-lights.js` 식)를 모터 한도 4.5 rad/s로 따라간다. pre는 웹 체이스(전반 2박, 후반 1박)로 세기를 바꾼다 |
| 빔 재질 `M_S2C_Beam` | 원뿔 겉면이 아니라 시선과 빔 축의 최근접 거리로 계산하는 볼류메트릭 빔이다. 단면은 가우시안, 밝기는 반지름에 반비례, 산란 손실과 끝 감쇠를 주고, 헤이즈는 높이에 따라 옅어지며 3D 노이즈로 흐른다. 광원 근처 핫스폿은 흰빛, 장면과 만나는 곳은 depth fade |
| 실광 | 하우스 스폿 9(세기 × house), 키 4(`23100 × show × (break ? .82 : 1 + .32 energy)` cd, K4600과 a/b 혼합), 무버 6(스폿 열을 따라감, 볼류메트릭 산란). 그림자는 끔 |
| 응원봉·폰 46,761개 | HISM 구체 3 cm, `M_S2C_Stick`이 웹 `lightPoints`처럼 팔레트·킥·에너지·house로 반짝임 |
| 헤이즈 | Exponential Height Fog + 볼류메트릭 포그. 밀도·소광을 `1 − .9 house`로 올리고, 안개 색을 팔레트 a·b와 에너지·킥으로 물들임 |
| 건축 발광 | 마스터 재질 셋의 발광 × `lerp(EmissiveShowLevel, 1, House)`. 사용자 요청에 따라 스탠드 벽·콘코스·보미토리·통로·링 렌즈는 공연 중 0. 스크린·LED·장비 표시등은 1, 장비 렌즈는 .03(빛은 빔 핫스폿이 대신) |
| 공용 파라미터 | `MPC_S2CShow`: House, Show, Time, Phase, Kick, Energy, Section, RoofSky, ScreenGlow, PalA–D |
| 노출 | 후처리 볼륨: 자동 노출 EV100 1.0–4.0, 블룸 .45 |

사용자 피드백으로 고친 것: 공연 중 벽이 너무 밝음(건축 발광을 house로 끔), 천장이 너무 어두움(웹 `uBounce` 추가), 그다음 천장이 너무 밝음(노출 하한 −2 → 1.0), 빔이 보이지 않음(빔 원뿔 메시가 저장되지 않아 맵이 찾지 못했음), 조명이 인위적임(위의 볼류메트릭 빔 재질), 헤이즈가 없음(헤이즈 연동과 실광 볼류메트릭 산란). 빔 재질의 인스턴스 위치는 `TRANSFORMPOSSOURCE_INSTANCE`로 얻는다. `LOCAL`은 ISM 컴포넌트 공간이라 모든 빔이 원점에서 시작하는 것으로 계산됐다.

### 음원 재생 연결

디렉터는 매 프레임 `US2CAudioSubsystem::GetPlaybackState()`를 읽고, `OnSongLoaded` 뒤 `GetAnalysisPcm()` → `AnalyzeSong`(백그라운드)으로 곡 맵을 설치한다. 키 입력은 O(파일 열기 → 재생), Space(재생/일시정지), ←/→(±5초)다. 시험용 명령줄은 `-S2CPlay=<파일>`(시작 1초 뒤 재생)과 `-S2CPreview=<초>`(그 위치부터 재생 중인 것처럼 조명만)다.

시험은 Antigravity의 합성 벡터 03(팝 구조 142.5초)을 44.1 kHz 스테레오 WAV(`.ue5-local\test-audio\pop-structure-44k.wav`)로 만들어 에디터 `-game`에서 재생했다(`ue-show7.log`).

- 곡 로드 142.50 s, 곡 맵 0.55 s: BPM 128.19, 비트 258, 마디 66, 킥 232, 섹션 8. 웹 기준 JSON과 같다.
- 재생과 함께 house가 0으로 내려가고, 위상·킥·에너지가 곡 위치를 따른다.
- 처음 만든 22.05 kHz WAV는 디코더가 규격 밖(44.1–192 kHz)이라고 거부했다. 오디오 오류는 이제 디렉터 로그에 `audio error:`로 남는다.
- **관찰:** 캡처 중 한 구간에서 5초 동안 곡 시간이 4.74초만 흘렀다. 패키지와 루프백 측정으로 확인이 필요하다.

**패키지 실행 (2026-11-23 23:56).** `20261123-235235-045-28820` 패키징은 237초, ExitCode 0이었다. 이 빌드부터 게임 실행 파일이 C++ 타깃 `Song2Concert\Binaries\Win64\Song2Concert.exe`다. `Run-Packaged.ps1 -Seconds 45 -ResX 2560 -ResY 1440 -ExecCmds 'stat unit' -ExtraArgs @('-S2CPlay=...pop-structure-44k.wav')`로 실행했다(`.ue5-local\runs\20261123-235646\`). 맵 로드, 디렉터, 곡 로드(142.50 s), 곡 맵(1.60 s, 웹과 같은 값), 재생 중 house 0까지 에디터와 같게 동작했다. 그러나 **창을 닫은 뒤 90초 안에 종료되지 않아 강제 종료했다(종료 코드 −1).** 오디오 합성기 해제나 분석 스레드가 종료를 막는 것으로 의심되며 원인 조사가 필요하다. 성능 캡처(`printwindow.png`, `stat.png`)는 아직 검토하지 않았다. 측정 시각에 Codex가 캡처를 동시에 돌렸을 수 있다.

**종료 멈춤 재시험 (2026-11-24 01:15).** 같은 패키지 `20261123-235235-045-28820`을 세 번 다시 실행했다. 모두 창을 닫은 뒤 5.5–5.8초 만에 종료 코드 0으로 끝났다.

| 실행 | 조건 | 결과 |
| --- | --- | --- |
| `runs\20261124-011436` | 720p, 음원 없음 | 5.5초 만에 종료 |
| `runs\20261124-011505` | 720p, `-S2CPlay` | 5.6초 만에 종료 |
| `runs\20261124-011556` | 멈췄던 실행과 같은 QHD, `stat unit`, `-S2CPlay` | 5.8초 만에 종료 |

QHD 실행의 다른 관찰은 이렇다.

- 곡 시간이 5초마다 5.01–5.02초씩 흘렀다. 앞서 본 4.74초 지연은 재현되지 않았다.
- 5초당 약 290–310프레임이 지나갔다(약 60 fps). 로그의 프레임 번호는 1000마다 0으로 돌아간다.

사용자는 23:56 실행 당시 사용량 한도로 작업을 멈추며 앱을 직접 껐을 것이라고 했다. 그래서 그 −1 종료는 코드 결함으로 보지 않는다.

**Codex 빔·헤이즈·팬라이트 (2026-11-24 00:00–00:54).** 상세 기록은 `docs/ue5/lighting/BEAMS_CODEX.md`, 전후 비교는 `.ue5-local\captures\codex-beams\comparison-720p.jpg`다.

변경 내용:

- 웹 큐를 이식했다(`S2CWebRig.*`: 역할 11개, 룩 교체, 프리코러스 조임, 브레이크 암전).
- 무빙 헤드의 요크·헤드에 팬·틸트를 적용했다(`S2CShowFixtures.cpp`).
- 빔을 닫힌 프록시 110개와 진입·진출점 적분 산란으로 바꿨다.
- 무대 주변에 Local Fog Volume 2개를 추가했다.
- 웹 팬라이트 45,679개를 옮겼다. **L** 키로 응원봉과 휴대폰 불빛을 전환한다.

Codex의 보고값은 이렇다.

- 720p GPU가 네 시점 모두 3.65–6.32 ms 줄었다.
- QHD GPU는 Chorus 13.84, Verse 11.99, Pre 16.02, Break 10.00 ms다.

Claude Code는 다음을 확인했다.

- QHD Chorus 캡처를 직접 봤다. 하얗게 포화되던 빔이 보라·주황의 옅은 산란으로 바뀌었고, 지붕 패널과 트러스가 보인다.
- 에디터 타깃을 다시 빌드했다(Succeeded).
- `Automation RunTests Song2Concert` 5/5 Success, EXIT CODE 0(`ue5/Saved/Logs/S2CAutomation-Claude2.log`).

빔의 경계가 이전보다 흐려 실제 공연의 선명한 빔 기둥과 다를 수 있다. 사용자 판정이 필요하다.

**실제 곡 재생으로 본 Codex 결과 (2026-11-24 01:20–01:38).** Codex는 `-S2CPreview`(곡 맵 없는 폴백 시계)로만 검증했다. 그래서 새 패키지로 곡 맵이 붙는 `-S2CPlay` 재생을 QHD에서 연속 촬영했다.

연속 촬영을 위해 `Run-Packaged.ps1`에 `-Shots N -ShotInterval s`를 추가했다. 테스트 곡 `pop-structure-44k.wav`의 섹션은 pre 30.7–44.9 s, chorus 44.9–59.9 s다.

| 실행 | 빌드 | 결과 |
| --- | --- | --- |
| `runs\20261124-012120` | `20261124-011711-656-33444` (Codex 그대로) | 정상 종료(6.2 s). 5초당 318–417프레임(약 64–83 fps). 곡 시간 오차 없음 |
| `runs\20261124-012402` | 같음 | 코러스 중간. 빔 대부분이 흰색이고, 화면 전체에 회백색 헤이즈가 깔린다. 지붕에 경계가 딱딱한 흰 타원이 있다. GPU 12.22 ms |
| `runs\20261124-012609\chorus-sheet.jpg` | 같음 | 코러스 9장. 흰색과 지붕 타원이 순간 플래시가 아니라 코러스 내내 이어진다 |
| `runs\20261124-013230\chorus-sheet.jpg` | `20261124-012923-212-14400` (지붕 실광 수정) | 지붕 타원이 사라졌다 |
| `runs\20261124-013644\chorus-sheet.jpg` | `20261124-013500-059-27184` (감쇠 수정) | 프리코러스 끝에서 코러스까지 12장. 코러스(7–11)는 흰 빔 다발이 선명하다. **프리코러스 끝(0–4)에는 화면 전체를 덮는 흰 안개 막이 남는다** |

Claude Code가 한 수정:

1. **무빙 스폿 실광 6개**(`create_dome_show.py`의 `spot(..., inner=0.15)`, `S2CShowDirector.cpp`의 `DriveLights`):
   - 내부 원뿔을 외곽의 60%에서 15%로 줄였다.
   - 레벨이 1을 넘지 않게 묶었다.
   - 위(지붕)를 향하면 밝기를 22%까지 낮춘다.
   - 지붕에 생기던 과노출된 딱딱한 원판이 부드러운 옅은 풀로 바뀌었다.
2. **빔 산란의 거리 감쇠**(`BEAM_HLSL`): 지수를 1.3에서 `lerp(1.3, 2.0, Softness)`로 바꿨다. 넓고 부드러운 워시·PAR는 역제곱에 가깝게 줄고, 좁은 빔은 웹 값 그대로다.
   - 코러스는 그대로 선명했다.
   - 프리코러스의 흰 막은 거의 줄지 않았다. 원인은 넓은 워시의 먼 끝이 아니라 다른 데 있다.

자동화 테스트는 다시 5/5 Success였다(`ue5/Saved/Logs/S2CAutomation-Claude3.log`). 화이트 룩은 웹 큐 규칙 그대로라 바꾸지 않았다. 규칙은 `S2CWebRig.cpp`에 있다: 룩 `Colour == 2`이면 빔·스폿이 흰색이 되고, 레벨이 1.2를 넘는 스트로브는 흰색 쪽으로 70% 섞인다.

**남은 문제: 프리코러스 끝의 흰 안개 막.** 후보는 셋이다.

- 키 라이트와 무빙 실광의 볼류메트릭 포그 산란
- 무대 주변 Local Fog Volume
- 객석을 향해 조여 오는 장비들

장비 종류와 실광을 하나씩 꺼 가며 분리해야 한다. 같은 구간을 웹에서 찍어 대조하는 것도 필요하다.

사용자는 이 결과에 "딱히 고칠 거 없다"고 판단했다(2026-11-24).

### 무대 LED 스크린 (2026-11-24 01:45–02:05)

웹의 세 LED 벽 내용을 옮겼다. 내용은 `core.js screenContent`, `art.js`, `stage.js applyArt`, LED 면은 `rig.js ledMaterial`이 기준이다. 웹은 벽마다 다음을 띄운다.

- 재생 중인 곡의 내장 앨범 아트. 없으면 기본 그림 'blue room sessions'(`App.jsx cover: 'blueRoom'`).
- 번진 배경, 비네트, 액자.
- NOW PLAYING / 제목(태그, 없으면 파일명) / 아티스트.
- 재생 전에는 앱 마크만.

| 파일 | 내용 |
| --- | --- |
| `docs/ue5/export-screen-art.mjs` | 웹 dist에서 대기 마크·blueRoom 커버 PNG와 벽별 기준 화면(`ref-*-idle/file.png`), 크기·밝기(`screens.json`)를 `.ue5-local/export/screens/`로 내보낸다 |
| `ue5/Content/NonAssets/Screens/cover-idle.png`, `cover-blueRoom.png` | 위 커버 두 장. 패키지에 비 UFS 파일로 들어간다 |
| `Show/S2CTrackMeta.*` | `metadata.js`의 FLAC(VORBIS_COMMENT, PICTURE, 앞의 ID3)과 WAV(`id3 ` 청크, LIST/INFO), ID3v1 해석. 앞표지 우선, UTF-16/UTF-8, 동기화 해제 |
| `Show/S2CScreenArt.*` | `screenContent` 배치 그대로 렌더 타깃(2048 폭)에 그린다. 넓은 벽(종횡비 ≥ 2.4)은 아트 왼쪽·글자 오른쪽, 그 밖은 가운데. 줄바꿈은 `wrapText`(한·중·일 글자 단위, 두 줄, "…") |
| `Show/S2CShowDirector.*` | 시작 시 대기 화면. `HandleSongLoaded`에서 태그를 읽어 벽을 다시 그리고, 룩 시드를 웹과 같은 `제목|아티스트`로 바꿨다(이전에는 파일명만 썼다). `-S2CScreenDump=<dir>`로 그린 벽을 PNG로 저장한다 |
| `ue5/scripts/create_dome_screens.py` | `M_S2C_LedScreen`(5 mm 픽셀 격자, 다이오드 마스크·모듈 이음매, 숄더 톤, 박자 펄스 `ScreenGlow`, 하우스 감광)과 벽별 MI를 만들고, `S_LED_screen_2/4/6` 액터에 `S2C.Screen`, `aspect=` 태그를 단다. `create_dome_show.py` 다음에 실행 |
| `Show/S2CTrackMetaTest.cpp` | 자동화 `Song2Concert.Show.TrackMeta`(FLAC 한글 태그·그림, WAV LIST/INFO 파일명 대체, ID3v2.3 UTF-16 제목·앞표지 우선) |

웹과 다르게 처리한 점:

- **합성 공간:** 벽은 브라우저 캔버스처럼 sRGB 값끼리 합성한다. 렌더 타깃은 선형 RGBA8이고 재질에서 sRGB를 디코드한다. 처음에 sRGB 타깃으로 그렸더니 번진 배경이 웹보다 밝고 진했다.
- **밉:** 캔버스 그리기는 밉 0만 채운다. 그대로 두면 멀리서 본 벽이 검게 나와서, 그린 뒤 `UpdateResourceImmediate(false)`로 밉을 만든다.
- **자간:** 캔버스 텍스트가 Slate 자간을 무시해서, 자간이 있는 줄(NOW PLAYING, 아티스트)은 글자 단위로 그린다.
- **글꼴:** 웹 글꼴(Inter Tight, JetBrains Mono)이 저장소에 없어 엔진의 Roboto Light와 DroidSansMono로 대신했다. 한글·일본어는 Roboto 합성 글꼴의 DroidSansFallback으로 나온다.
- **UV:** 웹 평면의 UV는 v가 위로 증가해 재질에서 v를 뒤집는다.

확인한 것:

- 렌더 타깃 덤프(`.ue5-local/captures/screens/screen-*.png`)가 웹 기준 화면과 같은 배치다. 대기 화면, `pop-structure-44k`(blueRoom), 한글 태그·커버를 넣은 `tagged-ko.wav`를 봤다. 테스트 파일은 scratchpad의 `make_tagged_wav.py`로 만들었다.
- 자동화 6/6 Success(`S2CAutomation-Claude4.log`). 시작 시 "Condition failed" 15줄은 이전 로그에도 있던 엔진 메시지다.
- 패키지 `20261124-020009-087-8948`을 QHD에서 `tagged-ko.wav`로 실행했다(`runs\20261124-020334\printwindow.png`).
  - 세 벽에 한글 제목(두 줄, "…"), 아티스트, 내장 커버가 바르게 나온다.
  - GPU 11.59 ms, VRAM 1.80 GB. 종료 5.6초, 코드 0.

아직 하지 않은 것(아래 "스크린 빛과 앨범 팔레트"에서 앞의 두 가지를 했다):

- 벽이 무대와 사람을 비추는 빛(웹 RectAreaLight). 벽 앞 헤이즈(`screenHaze`)는 돔에 없다.
- 실제 앨범 아트에서 조명 팔레트 뽑기(웹 `extractPalette`)
- 넓은 벽 외 IMAG·리본 종류(돔에는 없음)

### 스크린 빛과 앨범 팔레트 (2026-11-24 17:20–17:42)

| 파일 | 내용 |
| --- | --- |
| `Show/S2CPalette.*` | `core.js extractPalette`, `ledColor`, `cuspL`, `maxChroma`, `KELVIN`, `appPalette`를 그대로 옮겼다. 64² 축소, OKLab k-means(K ≤ 6, 결정적 시드), 같은 색 병합, 면적·채도 점수, 피부색 감점, duo/mono/neutral |
| `docs/ue5/export-palette-vectors.mjs`, `docs/ue5/palette/` | 웹 `extractPalette`를 Chrome에서 돌려 만든 기준. 시험 커버 6장(두 색, 한 색, 무채색, 피부+파랑, 세 색, 그라디언트+원)과 `expected.json` |
| `Show/S2CPaletteTest.cpp` | 자동화 `Song2Concert.Show.Palette`. 6장 모두 종류가 같고, a–d 채널 최대 오차는 0.0045(그라디언트) 이하, 단색 블록은 0.0016 이하 |
| `Show/S2CShowDirector.*` | 내장 그림이 있으면 추출 팔레트, 없으면(기본 그림, 대기) 앱 팔레트(`art.js install`). 팔레트는 웹처럼 `min(1, 2.2 dt)`로 옮겨 간다. NOW PLAYING 색도 새 팔레트의 a에서 정한다 |
| `ue5/scripts/create_dome_screens.py` | 메인 벽 앞 10 cm에 45×18.4 m `RectLight`(`Show_ScreenLight`, 태그 `S2C.ScreenLight`, 단위 nits, 그림자 없음)를 둔다. 웹도 메인 벽에만 빛을 준다(`light: true`) |

면광원 세기는 웹 `stage.js` 공식 그대로다.

```
intensity = lum × uBright(1.85) × 0.82 × (0.9 + 0.2·glow) × (1 − 0.45·house) × 1.6
```

- `lum`은 그린 메인 벽을 한 번 읽어 낸 sRGB 평균을 선형으로 바꾼 값의 최대 채널에 `Expo`를 곱한 것이다(`regionColor`).
- 색은 그 평균을 최대 채널로 나눈 값이다.
- three.js RectAreaLight 세기는 휘도(nit)라 UE에서도 nits로 맞췄다.
- 시험 곡에서는 0.26 nit 안팎이라 A25에서는 거의 보이지 않는다. 웹도 같은 크기다.
- `-S2CScreenLightScale=40`으로 키우면 지붕과 객석이 화면 색으로 물든다. 빛이 실제로 닿는 것은 이렇게 확인했다(`.ue5-local/captures/screens/light-x40.png`). 기본값은 1이다.

확인한 것:

- 자동화 7/7 Success(`S2CAutomation-Claude5.log`).
- 패키지 `20261124-173515-892-11808`을 QHD에서 `tagged-ko.wav`로 돌렸다.
  - 로그에 팔레트 `duo a #5917FF b #EC15D7 c #FFCF35 d #DCDDE8`이 찍히고, 팬라이트·지붕·빔이 보라·마젠타·노랑으로 바뀐다.
  - 화면 빛은 `#FFA1F5`, 레벨 0.107이다.
  - 종료는 정상(코드 0)이다.
- 면광원 비용을 같은 시점(곡 약 42 s, 프리코러스 끝) 다섯 프레임으로 A/B했다(`runs\20261124-173946`, `runs\20261124-174045`, `runs\screenlight-ab-stat.png`). GPU 평균은 면광원 0일 때 15.94 ms, 1일 때 16.29 ms로 약 +0.35 ms다.
- **이 구간은 면광원 없이도 프레임 17.2–17.9 ms로 QHD 60 fps 예산을 조금 넘는다.** Codex의 프리코러스 16.02 ms(GPU)와 같은 구간이다. 이 구간의 성능 최적화가 필요하다.
- FLAC 파일 실물 재생 확인(자동화 테스트로만 확인)

### 성능 최적화 (2026-11-24 17:45–18:07)

`-S2CProfileAt=<곡 초>[,...]`를 넣었다. 그 곡 시점에 `ProfileGPU`를 실행해 결과를 로그에 남긴다. `ue5/scripts/summarize_profilegpu.py <log> --min 0.2 --depth 4`는 그 로그를 패스 트리로 요약한다.

패키지 QHD에서 `tagged-ko.wav` 25 s(벌스), 42 s(프리코러스 끝), 52 s(코러스)를 프로파일했다. 로그는 `.ue5-local/captures/perf/profile-*-pkg.log`다. 에디터 `-game`은 창이 QHD로 열리지 않고 ProfileGPU가 프로파일러 창을 띄워 쓰지 않았다.

| 원인 | 기존 비용 | 조치 |
| --- | --- | --- |
| TSR `UpdateHistory` | 2.6–3.6 ms. 엔진의 `sg.AntiAliasingQuality=3`이 히스토리를 출력의 200 %(5120×2880)로 둔다 | `ue5/Config/DefaultScalability.ini` `[AntiAliasingQuality@3] r.TSR.History.ScreenPercentage=100`. 업데이트 품질(Epic)은 그대로 |
| 반투명(After DOF, 1552×873) | 벌스 0.67, 프리코러스 끝 4.0, 코러스 2.2 ms. 빔 볼륨이 객석을 덮을 때 커진다 | `DefaultEngine.ini [SystemSettings] r.SeparateTranslucencyScreenPercentage=50`, `r.SeparateTranslucencyUpsampleMode=1`(깊이 기준 최근접) |
| 응원봉이 반 해상도에서 뭉개짐 | — | `M_S2C_Stick`(`create_dome_show.py`)과 `M_S2C_Translucent`(`convert_dome_materials.py`)를 Before DOF(전체 해상도)로 옮겼다. After DOF에는 빔만 남는다 |

재생성 순서는 `convert_dome_materials.py` → `create_dome_show.py` → `create_dome_screens.py`, 패키지는 `20261124-180153-888-13896`이다.

씬 GPU(ProfileGPU, ms):

| 시점 | 기존 | 최적화 | TSR | 반투명 |
| --- | ---: | ---: | --- | --- |
| 벌스 25 s | 12.18 | 7.71 | 5.32 → 2.22 | 0.67 → 0.20 |
| 프리코러스 끝 42 s | 14.52 | 8.75 | 4.47 → 2.27 | 4.02 → 1.04 |
| 코러스 52 s | 13.25 | 8.13 | 5.00 → 2.27 | 2.15 → 0.38 |

가장 무거운 순간(곡 약 42 s)의 `stat unit` 다섯 프레임은 `.ue5-local/captures/perf/opt-ab-stat.png`에 있다(위가 기존, 아래가 최적화).

- 기존: Frame 17.3–17.9 ms, GPU 15.7–16.8 ms
- 최적화: Frame 10.7–11.9 ms, GPU 9.7–10.4 ms. 약 84–94 fps로, QHD 60 fps 예산(16.67 ms) 안에 넉넉히 들어온다.

화질은 같은 순간 원본 픽셀 크롭으로 비교했다(`ab-crop-1.png`: 응원봉까지 반 해상도, `ab-crop-2.png`: 최종).

- 빔은 반 해상도에서도 차이가 거의 없다.
- 응원봉은 반 해상도에서 점이 커지고 뭉개졌다. Before DOF로 옮긴 뒤 원래대로 돌아왔다.

자동화는 7/7 Success다(`S2CAutomation-Claude6.log`).

남은 확인: 다른 좌석(필드 앞줄, 4층)과 곡 전체의 프레임타임, TSR 히스토리 100 %에서 가는 트러스·케이블의 반짝임(정지 캡처로는 보이지 않음).

### 커밋, 지직거림, 동기 실측, 스트로브·블라인더, 연출 대조 (2026-11-24 18:10–19:00)

**커밋.** `32eecf6`이다. UE 바이너리와 대용량 테스트 데이터는 Git LFS(`.gitattributes`)이고, 파일 964개다. 원격 푸시는 하지 않았다.

**무대 기물·뒤 막 지직거림.** `-S2CFreezeAt=<장면 초>`를 넣었다. 그 시점부터 디렉터가 아무것도 바꾸지 않는다. `ue5/scripts/temporal_noise.py`는 멈춘 장면을 연속 캡처해 프레임 사이 휘도 표준편차로 히트맵을 만든다.

- 흔들림은 무대 뒤 장비 줄(앰프·드럼·스택), 무대 앞 가장자리, 뒤 막에 몰렸다. 80 m 거리의 밝고 작은 기물이 TSR 지터에 흔들리는 현상이다.

| 설정(QHD, 멈춘 장면) | 무대 기물 흔들림 | 뒤 막 | GPU |
| --- | ---: | ---: | ---: |
| 내부 해상도 60.6 %(기본) | 4.9 % | 0.24 % | 9.0 ms |
| 빔 전체 해상도 | 5.0 % | 0.29 % | — |
| TSR 히스토리 200 % | 3.3 % | 0.19 % | — |
| **내부 해상도 75 %** | **2.3 %** | **0.03 %** | **11.9 ms** |
| 75 % + 히스토리 200 % | 3.0 % | 0.30 % | 14.3 ms |
| 네이티브 100 % | 1.9 % | 0.04 % | 18.6 ms |

빔 반 해상도는 원인이 아니었다. `DefaultEngine.ini`에 `r.ScreenPercentage=75`를 넣었고, 패키지 stat의 RenderRes 75.0 %로 적용을 확인했다.

**빛과 소리 동기 실측.** `-S2CSyncProbe=<dir>`(`Show/S2CSyncProbe.*`)는 두 가지를 같은 QPC 시계로 남긴다. 하나는 Windows 기본 출력의 WASAPI 루프백(패킷마다 QPC 시각)이고, 다른 하나는 조명이 쓴 곡 시간(프레임마다)이다. `ue5/scripts/sync_probe.py`가 원곡과 상호상관해 차이를 낸다.

- 시험 신호는 `ue5/scripts/make_sync_track.py`의 무작위 노이즈 버스트다. 반복이 있는 합성 곡은 박자마다 상관 봉우리가 생겨 쓸 수 없었다.
- 보정 전(에디터, `-S2CWet=0`): 32구간 모두 상관 > 0.5였다. 조명이 쓰는 곡 시간이 PC 출력보다 **+46.4 ms 앞섰다**(표준편차 2.8 ms). 오디오 모듈의 출력 지연 추정 35 ms에 대해 실측 지연은 약 81 ms다.
- 보정 1: 디렉터 `OutputLatencyMs = 81`(`-S2COutputLatencyMs`)을 오디오의 `OutputLatencyOffsetSec`에 넣는다. Codex 코드는 바꾸지 않았다.
- 보정 2: 조명을 화면 지연만큼 앞당긴다(`bLeadForDisplay`, 2 × 평균 프레임 시간, 8–50 ms). 이 부분은 추정이고, 실측하려면 광센서가 필요하다.
- **보정 후 재측정은 하지 못했다.** 그 실행에서는 루프백이 전부 0이었다. 시스템 출력이 음소거됐거나 장치가 바뀐 것으로 보인다. 소리를 켠 상태로 다시 재야 한다.

**LED 스트로브와 블라인더.** 웹 돔에는 블라인더 4대(따뜻한 객석 조명)와 스트로브 4대(차가운 흰 바)가 있는데, UE에는 본체만 들어와 있었다.

- 발광면(`I_DG1_47`, `I_DG1_49`)은 꺼진 색으로 고정돼 있었고, 넓은 빔과 구동이 빠져 있었다.
- 웹 `runBlinders`, `runStrobes`를 `S2C::WebRig::FlashTarget`으로 옮겼다.
- `create_dome_show.py`가 다음을 만든다.
  - 발광면 재질 `M_S2C_FlashFace`(인스턴스 색)
  - 웹과 같은 넓은 빔(각 0.42/0.6 rad, 길이 40/24 m, soft 0.95)
  - 장비마다 실광(블라인더 60,000 cd, 스트로브 45,000 cd)
- 동작:
  - 코러스 진입: 블라인더 풀 점등과 스트로브 20 Hz 버스트
  - 코러스: 킥에 스트로브
  - 프리코러스 끝 15 %: 스트로브 16분음표, 블라인더 필라멘트 0.3
  - 브리지 롤, 댄스

**연출 대조(같은 곡 `pop-structure-44k.wav`, 같은 곡 시점).** 도구는 셋이다.

- `docs/ue5/capture-web-show.mjs`: 웹을 GPU Chrome에서 실시간 재생하며 곡 시간마다 캡처한다.
- `-S2CShotAt=..., -S2CShotDir=`: UE 쪽 같은 시점 캡처
- `ue5/scripts/pair_sheet.py`: 웹·UE를 나란히 놓는다

결과는 `.ue5-local/captures/show-review/pair-verse-pre.jpg`, `pair-pre-chorus.jpg`다. 웹 곡 맵 섹션은 UE와 같다(프리 30.65–44.93 s).

- 벌스→프리(30.65 s): **웹도 빔을 거의 다 끄고** 45 %에서 빌드한다. 31–36 s 웹 화면에는 빔이 거의 없다. 사용자가 본 "꺼졌다가 전환"은 웹 연출 그대로다.
- 프리 중반~끝(36–44.6 s): 웹은 어둡고, 끝에 블라인더 필라멘트만 달아오르며, 지붕은 주황이다. **UE는 흰 안개가 화면을 덮는다.** 트러스 장비 92대가 객석 가운데를 향하고, 이 곡의 룩(`col == 2`)에서 빔·스폿이 흰색이다. UE 빔 산란이 웹보다 훨씬 강하게 보인다. 웹이 객석을 향한 빔을 바닥에서 자르는 방식과 세기 환산을 맞춰야 한다. 앞서 사용자가 "고칠 것 없다"고 한 흰 막과 같은 현상이지만, 웹과 나란히 보면 웹에는 없다.
- 코러스 진입(44.93 s): 웹은 지붕까지 하얗게 터진다. UE는 새 스트로브·블라인더로 흰 빔이 터지지만 지붕을 밝히는 힘이 약하다.
- 코러스 본편: 둘이 비슷하다.

자동화는 7/7 Success다(`S2CAutomation-Claude7.log`). 패키지는 `20261124-184052-146-10536`이다.

### 앱 UI 1차 (2026-11-24 20:00–21:30)

새로 만든 것:

- **라이브러리·큐:** `App/S2CLibrary`. 스캔 폴더, 백그라운드 스캔, 아티스트 > 앨범 > 디스크 > 트랙 정렬, 웹 QueuePanel 방식 큐, 곡이 끝나면 다음 곡, `Saved/S2CLibrary.json`.
- **베뉴·좌석 데이터:** `App/S2CVenues`, `docs/ue5/export-venue-ui-data.mjs` → `Content/NonAssets/Venues/`. 베뉴 7곳, 돔 좌석 41,896석, 블록 지도 다각형.
- **좌석 이동:** 디렉터 `MoveToSeat`. 눈 위치는 walk.js와 같고, 그 자리의 관객·응원봉을 숨긴다. B13-27-241로 옮겨 카메라와 관객 4명이 빠지는 것을 확인했다(`.ue5-local/captures/ui/ue-hud-seat-b13.png`).
- **HUD 1차:** `App/SS2CHud.cpp`. 기능(노래 창, 큐, 베뉴 창, 하단바)은 패키지에서 확인했다(`runs\20261124-205846`). 다만 **사용자가 "웹 그대로"를 요구했고 디자인이 다르다.**
- **웹 디자인 기반:** 웹 글꼴 13종(`Content/NonAssets/Fonts`, Google Fonts OFL, 사용자 승인), `App/S2CUiStyle`, `App/S2CUiWidgets`(1 px 슬라이더, 로고·효과 아이콘, 돔 블록 지도)를 만들었다. 빌드는 통과하지만 아직 HUD에 쓰지 않았다.
- **오디오:** 라이브 판별 읽기용 `IsLiveTrack()`을 추가했다(DSP는 그대로).
- **디렉터:**
  - 조명 데스크 API: `CallPart`, `Hit`(블라인더·스트로브), `SetPhones`, `SetEffects`
  - 테스트 인자: `-S2CPanel=`, `-S2CLibraryFolder=`, `-S2CEnqueueAll`, `-S2CSeat=`, `-S2CNoHud`
- **빌드 설정:** `Song2Concert.Build.cs`에 `bUseUnity = false`를 넣었다. 새 파일이 들어가며 유니티 묶음이 바뀌어 Audio 파일의 C4459가 오류로 났다.

**HUD를 웹 디자인대로 다시 쓰는 작업은 Codex에 넘겼다:** `docs/ue5/CODEX-HANDOFF-UI.md`(웹 사양 표와 프롬프트 포함).

**다음 작업.** 웹 디자인 HUD(Codex), 프리코러스 흰 안개를 웹에 맞추기, 동기 보정 후 재측정, 코러스 진입 지붕 플래시, 다른 좌석·곡 전체 프레임타임, 인스턴스별 색, ±5 ms 실출력 검증, 프리코러스 QHD 여유(16.02 ms), 다른 좌석·곡 전체 프레임타임, 커밋이 남았다.


## 변경 파일과 인계

| 파일 | 내용 |
| --- | --- |
| `docs/ue5/HANDOFF.md` | 첫 세션 기록과 재현 명령 |
| `docs/ue5/measure-web-baseline.mjs` | 도쿄 돔 `?debug` 재현 및 로컬 캡처 |
| `ue5/scripts/Package-Win64.ps1` | UE 설치 확인, Turnkey Win64, Development 패키징, 로그와 실행 파일 경로 출력 |
| `ue5/scripts/Run-Packaged.ps1` | 패키징 앱 실행, 게임 창 캡처와 엔진 스크린샷, 정상 종료 요청, 종료 코드·로그 수집 |
| `ue5/Song2Concert.uproject`, `ue5/Config/*.ini` | Blank(Blueprint) 프로젝트. UE 5.8, 시작 맵 `/Game/Maps/Start`, Editor 전용 Python·Geometry Script |
| `ue5/scripts/create_start_map.py` | 시작 맵 생성(헤드리스 에디터) |
| `ue5/Content/Maps/Start.umap` | 생성된 시작 맵 |
| `ue5/scripts/import_tokyo_dome_general_seat.py` | 좌석 GLB Interchange 임포트와 원본 대조 JSON |
| `ue5/Content/Porting/TokyoDome/**` | 임포트된 좌석 메시, Interchange 재질 인스턴스, 좌석용 `MI_TokyoDomeGeneralSeat` |
| `ue5/Content/Porting/Materials/M_VertexColorPBR.uasset` | 정점 컬러 × `BaseColorFactor` 마스터 재질(양면) |
| `ue5/scripts/create_seat_test_map.py`, `ue5/Content/Dev/**` | 좌석 렌더 비교용 시험 맵과 마커 재질, 일반석 배치 맵 `DomeSeats` |
| `docs/ue5/export-dome-seats.mjs` | 앱이 렌더한 도쿄 돔 GLB 좌석 행렬, A25 6열 4번 카메라, 좌석 마스크 내보내기 |
| `ue5/scripts/create_dome_general_seats.py` | 내보낸 일반석 39,177개를 HISM으로 배치하고 카메라를 둔다 |
| `docs/ue5/compare_dome_seat_masks.py` | 웹·UE 좌석 실루엣 IoU 비교 |
| `docs/ue5/web-dome-session.mjs`, `probe-dome-scene.mjs`, `export-dome-venue.mjs` | 웹 도쿄 돔 진입 공통 모듈, 장면 구성 조사, 장면 전체 GLB·JSON 내보내기 |
| `ue5/scripts/import_dome_venue.py`, `convert_dome_materials.py`, `create_dome_venue_map.py` | 장면 임포트, 프로젝트 마스터 재질 변환, `TokyoDomeGeneral` 맵 조립 |
| `ue5/Content/Maps/TokyoDomeGeneral.umap`, `ue5/Content/Porting/TokyoDome/Venue/**`, `ue5/Content/Porting/Materials/M_S2C_*` | 도쿄 돔 맵, 메시·텍스처·MI, 마스터 재질 |
| `ue5/Config/DefaultEngine.ini`, `DefaultGame.ini` | 게임 시작 맵을 `TokyoDomeGeneral`로, 쿡 대상에 추가(에디터 시작 맵은 `Start` 유지) |
| `docs/ue5/PARALLEL-PROMPTS.md` | 외부 도구 작업 A–E 프롬프트 |
| `docs/ue5/audio/*`, `docs/ue5/audio-ue/*`, `docs/ue5/lighting/*`, `docs/ue5/render/*` | 외부 도구 결과(아래 "외부 도구 결과" 참고) |
| `ue5/scripts/Capture-EditorGame.ps1` | 에디터 바이너리 `-game` 실행, 게임 창 캡처, 종료와 로그 수집 |
| `docs/ue5/render-seat-reference.mjs` | 같은 좌석·카메라를 three.js로 렌더한 웹 기준 이미지 |
| `docs/ue5/compare_seat_renders.py` | UE·웹 기본색 렌더의 실루엣 IoU와 색 오차 비교 |
| `.gitignore` | `.ue5-local/`과 UE 캐시·빌드·IDE 출력, 쿡이 만드는 `ue5/Build/Windows/FileOpenOrder/` 제외. 기존 `node_modules`, `dist`, `*.flac`, `*.wav` 제외 규칙 유지 |

개인 음원은 저장소 밖에 두고 파일 선택기로 불러온다. 패키징 아카이브는 `.ue5-local/packages/`에 둔다. 원격 반영은 사용자의 별도 지시 후 진행한다.

같은 세션의 KSPO DOME 1·2층 단 연결, 360 FOH 후면, 콘코스 점등 수정은 사용자 요청에 따라 GitHub `main`의 `01a10b9095a0d21d5523ba6adabbf3c18165f9c4`에 올렸다. `docs/KSPO_DOME_HANDOFF.ko.md`에 검증 기록을 남겼다. UE 워크트리는 웹 기준선 SHA에서 시작한 상태다.

첫 작업(엔진 확정, Win64 Turnkey, Development `.exe` 실행, 단일 좌석 축·스케일·피벗 확정)은 끝났다. 위 기록이 그 결과다. 모든 UE 변경은 이 워크트리에 커밋하지 않은 채로 있다.

**다음 작업**은 다음 순서로 진행한다.

1. ~~좌석 하나를 시험 맵에 놓고 웹과 색·방향을 비교한다.~~ 완료(위 렌더 비교). 이 과정에서 정점 컬러 재질을 고쳤다.
2. ~~일반 모드 좌석 배치와 A25 6열 4번 시점 맞춤~~, ~~스탠드·지붕·무대·나머지 좌석~~ 완료(위 "도쿄 돔 전체 장면 이식"). 먼 거리용 좌석 GLB는 Nanite가 대신하므로 옮기지 않았다. 남은 것은 위 "아직 옮기지 않은 것" 표의 항목이다.
3. C++ 모듈을 추가한다. 사용자가 고른 FLAC/WAV를 런타임에 디코드해 재생하고, 웹 도쿄 돔 음향의 IR을 WAV로 내보내 Convolution Reverb 서브믹스에 건다. 재생 위치를 조명 타임라인의 시계로 쓴다.

### 외부 도구 결과 (2026-11-23)

사용할 수 있는 도구는 Codex·Antigravity(로컬 저장소 접근)와 GPT 6.2 Sol·Gemini 4 Carbon(파일 접근 없는 LLM)이다. 프롬프트는 `docs/ue5/PARALLEL-PROMPTS.md`에 있다. 각 결과는 Claude Code가 아래와 같이 대조했다.

| 작업 | 도구 | 산출물 | Claude Code 대조 결과 |
| --- | --- | --- | --- |
| A. 도쿄 돔 음향 사양과 IR | Codex | `docs/ue5/audio/TOKYO_DOME_AUDIO_SPEC.md`(24,318 B), `export-dome-ir.mjs`, `.ue5-local/export/ir/*.wav` | 스크립트를 다시 실행해 WAV가 바이트 단위로 같음을 확인했다(seed 422, 48 kHz, 4ch, 5.00 s). 중역 RT60 모델 3.63 s → 측정 3.72 s, EDT 1.93 s, C80 7.10 dB. 청취점 FOH `[92, 70, 1.6]`는 `venuerooms.js:375`와 같다. 채널 순서 L→L, L→R, R→L, R→R은 `impulse.js`(음원별로 귀 L, R 순서)와 Web Audio 4채널 규약과 맞다. **관찰:** 교차 채널 피크(0.46)가 같은 쪽(0.04)의 약 10배다. 웹 모델의 결과이므로 UE는 그대로 따른다. 웹 쪽의 좌우가 의도대로인지는 사용자 확인이 필요하다(오디오 코드는 수정하지 않음) |
| B. UE 5.8 런타임 오디오 설계 | Antigravity | `docs/ue5/audio-ue/UE58_RUNTIME_AUDIO_DESIGN.md`(73,753 B) | `FConvolutionReverbSettings::NormalizationVolume = -24.f`(`Synthesis/Public/ConvolutionReverb.h:44`)를 확인했다. 구현 시 명시적으로 덮어쓴다. `DesktopPlatform`은 `Engine/Source/Developer` 모듈이라 Shipping 파일 대화상자로 쓸 수 없고, Win32 `IFileOpenDialog` 권고가 맞다. 권장 구조: `ISoundGenerator` + dr_flac/dr_wav + `Audio::FConvolutionReverb`(true-stereo) + 렌더 스레드 샘플 카운터 시계 |
| C. 조명–재생 위치 동기화 사양 | Codex | `docs/ue5/lighting/LIGHT_SYNC_SPEC.md`(36,206 B) | 하우스 스폿 9기는 내보낸 조명 9개와 같다. 응원봉 씬 2초 전환은 `stage.js`와 같다. `house` 초깃값 1(`stage.js:81`)과 갱신식(`stage.js:335`)을 확인했다. 조명 구현 때 전체를 대조한다 |
| D. 재질 설계 | Gemini 4 Carbon | `docs/ue5/render/MATERIALS_PROPOSAL_GEMINI4CARBON.md`(요약 정리) | "정점 컬러에 2.2 감마를 적용하라"는 이 프로젝트 경로에서는 틀렸다(좌석 비교에서 선형 일치 확인). "Fast Gradient 3D 노이즈는 텍스처 0"도 틀렸다. PBR 수치는 대부분 추정이다 |
| F. 런타임 음원 재생 | Codex | `ue5/Source/Song2Concert/*/Audio/**`, `ue5/Source/ThirdParty/dr_libs/**`(커밋 `e381981`), `ue5/Content/NonAssets/IR/tokyo-dome-general.wav`, `docs/ue5/audio-impl/AUDIO_IMPL.md`와 fixtures | 자동화 테스트 4개를 Claude Code가 직접 다시 실행해 모두 Success. `~FConvolutionReverb` 미공개 심볼 링크 오류는 Synthesis 소스 이펙트 래퍼가 잔향을 소유하는 방식으로 해결됨. 실제 재생 연결(위 "음원 재생 연결")을 확인했다. IR과 fixtures는 `.gitignore` 예외로 추적한다. ±5 ms의 실출력 검증(루프백)은 미확인 |
| G. 곡 분석 C++ 이식 | Antigravity | `ue5/Source/Song2Concert/*/Analysis/**`, `docs/ue5/analysis/**`(벡터 6종, 비교 하니스, `SONGMAP_PORT.md`) | `songmap_compare.exe`를 다시 실행해 6개 모두 PASS, UE 자동화 `Analysis.SongMapVectors` Success. 실재생에서도 벡터 03 결과가 웹과 같았다. 하니스 산출물(exe, obj, pdb)은 `.gitignore`로 제외 |
| E. QHD 60fps 렌더링 설정 | GPT 6.2 Sol | `docs/ue5/render/QHD60_PROPOSAL_GPT62SOL.md` | 제안한 콘솔 변수 10개가 설치된 5.8.4에 모두 있다(`BaseScalability.ini` 줄 번호 기록). GPU 예산표와 DLSS는 미측정이다. 장면과 조명이 들어간 뒤 측정하며 하나씩 적용한다 |

추가로 사용할 수 있는 선택지는 **6.2 Sol, Gemini 4 Carbon, Gemini 4 Argon, Antigravity**다. Claude Code가 진행 상황을 보고 작업별 배정을 결정한다. 도움이 필요하면 사용자에게 사용할 모델 또는 도구와 선택 이유, 그대로 복사해 실행할 프롬프트, 제공할 파일·로그·스크린샷 등 입력, 돌려받을 결과 형식을 한 번에 구체적으로 요청한다. 사용자는 해당 환경에서 실행한 결과를 Claude Code에 전달한다. Claude Code는 결과를 기준 SHA의 코드와 자체 실행 로그에 대조한 뒤 반영 여부를 결정한다.

### 3차: 조작·UI·FOH 모니터와 Antigravity 시각 품질 병합 (2026-11-25 00:00–01:00)

분업 프롬프트는 `docs/ue5/PARALLEL-PROMPTS-3.md`, Antigravity 보고는 `docs/ue5/VISUALS-ANTIGRAVITY.md`에 있다. 두 워크트리는 동시에 패키징할 수 없다(UAT는 머신당 하나). `Package-Win64.ps1`은 이제 `-WaitForUATMutex`로 기다린다.

**Claude Code 작업과 패키지 실측**

| 항목 | 구현 | 확인 |
| --- | --- | --- |
| WASD+Shift, 드래그 시점 | `Show/S2CWalk.*`가 walk.js를 이식했다. 바닥·벽은 라인 트레이스로 찾고, 군중·좌석 ISM(인스턴스 > 64)은 제외한다. 바닥이 없으면 눈높이를 고정하고 걷는다. | 좌석 아래 바닥 Z 204.8 cm를 찾았고 크라우드 컴포넌트 57개를 제외했다. 300 px 드래그가 약 70°(웹 lookRate)였다. |
| 실행 순서 앨범아트 | HUD `ArtFor`가 태그 그림을 스레드 풀에서 72 px로 디코드하고 앨범마다 캐시한다. | 커버 있는 Sessions 2곡이 표시됐다. |
| 곡 로딩 UI | 디렉터 `IsLoading()`(라이브러리 `GetLoadSerial`, `-S2CPlay`). 재생 버튼에 PlayFace 링, PLAYING 칸에 LOADING…을 띄운다. | N으로 다음 곡을 불렀을 때 링이 나타났다가 ⏸로 돌아왔다. |
| 백그라운드 재생 | `FApp::SetUnfocusedVolumeMultiplier(1)`(엔진 기본은 비포커스 음소거) | WASAPI 루프백 RMS가 최소화 전후 0.12–0.15, 최소화 중 0.12–0.13이었다. |
| FOH 좌석 | `MoveToFoh()`(dome.js eye (0, 2.6, 122)). 블록 셀렉트에 FOH (ARENA)를 넣었고, `-S2CSeat=FOH-0-0`로도 갈 수 있다. | 시점과 베뉴 창(FOH · ARENA, ROW/SEAT 비활성)을 확인했다. |
| FOH 팬라이트 맵 | `Show/S2CFanMap.*`: 스틱 액터만 보는 원거리 좁은 화각 캡처(스틱 재질이 원근 투영으로 px 크기를 잡기 때문)와 무대 외곽선을 그려 `I_foh_28`의 `Fan_map_display` 슬롯에 LED 재질로 올린다. 데스크 28 m 안에서 10 Hz로 그린다. | `-S2CScreenDump`의 `fanmap.png`에서 무대가 위쪽이었고 플로어 블록·스탠드 스틱을 확인했다. |
| HIT 키 | `=`(사용자 지정, 웹은 +) | 무대 평균 밝기가 46 → 91(120 ms 뒤) → 47로 바뀌었다. |

**Antigravity 결과 병합.** 무대 런웨이 키 조명 각도 축소, 블라인더·스트로브 빔 방향 교정과 플레어, 블룸 0.38, 무대 막과 LED 바와 장비 재질 교체, 메인 스크린 RT 4096이 들어갔다. 지직거림은 무대 기물 >0.02 픽셀이 1.46 %에서 0.22 %로 줄었다. Antigravity만 바꾼 파일은 그대로 복사했다. 두 쪽이 다 고친 `S2CShowDirector.*`는 줄끝을 맞춘 뒤 3방향 병합했고 충돌은 없었다. 병합 패키지는 `20261125-004920-783-25624`, 자동화는 7/7이다. A25 6열 4번에서 코러스 진입과 본편이 웹처럼 흰 빛으로 가득 찬다. 블라인더 램프 4개가 터지는 모습이 새로 보인다.

**FOH 모니터 세 개와 앉기 (2026-11-25 19:00–19:50).**

- `Show/S2CFohScreens.*`는 foh-screens.js의 drawShow, drawRoom, drawLight를 캔버스 렌더 타깃에 그대로 옮겼다. 슬롯 이름 `Audio_channel_display`, `Audio_routing_display`, `Cue_stack_monitor`에 LED 재질(Bright 0.82)을 올린다.
  - SHOW: 베뉴, ON AIR, 슬리브, 제목, 곡 맵 파형과 플레이헤드, 시간, 다음 곡.
  - ROOM: 30밴드 RTA와 방 수치 8개. RTA는 재생 위치의 디코드 PCM으로 계산한다. WebAudio AnalyserNode와 같이 1024점 Blackman, smoothing 0.8, −100…−30 dB이고, 분석 PCM이 22.05 kHz라 11 kHz 위는 낮게 나온다.
  - CUES: 12큐와 키(HIT은 =), 현재·다음 큐, 남은 시간, 비트.
  - 4/20/10 Hz로 그리고 28 m 안에서만 그린다. 캔버스 텍스트는 UFont가 있어야 그려지므로(`HasValidText`) 웹 글꼴 컴포지트를 런타임 UFont로 감쌌다. `-S2CScreenDump`가 `foh-show/room/light.png`를 남긴다.
- 앉기: walk.js와 같다. 걷다가 3초 멈췄을 때 0.9 m 안에 좌석이 있고, 그 좌석 위치보다 5 cm 아래에서 50 m 위 사이에 서 있으면 앉는다(눈 1.2 m). 좌석은 stands.js seatFinder처럼 2 m 칸 격자로 찾는다(41,896석, 4,044칸). 걷는 동안 좌석 표시가 바뀌고, 좌석 밖에서는 들어온 좌석(home)으로 돌아간다. 앉으면 그 자리의 관객과 응원봉이 비켜난다.
  - 패키지 확인: A25 6-4에서 D를 0.7 s 누르니 6-1로 바뀌었고 "sat down at A25 row 6 seat 1"(4 인스턴스)이 기록됐다. 무대 화면 세로 위치가 505 → 520(서기) → 507(앉기)로 바뀌었다.
- 최종 패키지 `20261125-194413-719-19404`, 자동화 7/7.

**남은 것.** 코러스 진입 때 지붕에 무버 스폿 원형 풀 하나가 남아 있다.
