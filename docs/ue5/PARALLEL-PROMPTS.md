# UE5 포팅: 다른 모델에 맡길 병렬 작업

2026-11-23 · Claude Code가 작성

사용할 도구는 네 가지입니다.

- **Codex**, **Antigravity:** 이 PC에서 로컬 저장소를 읽고 명령을 실행할 수 있습니다.
- **GPT 6.2 Sol**, **Gemini 4 Carbon:** 파일을 읽지 못하는 일반 LLM입니다. 프롬프트만으로 끝나는 지식·설계 작업을 맡깁니다. 필요한 사실은 프롬프트 안에 모두 적었습니다.

지금 Claude Code는 도쿄 돔 **화면 쪽 전체**를 옮기고 있습니다. 일반석 39,177개는 이미 배치했고, 지금은 스탠드 구조물, 지붕, 무대, 나머지 좌석을 옮기는 중입니다. 아래 다섯 작업은 이 일과 파일이 겹치지 않아 동시에 진행할 수 있습니다.

A–C는 **읽기와 새 파일 작성만** 합니다. 기존 소스(`src/`, `scripts/`, `ue5/`)는 고치지 않고 커밋과 푸시도 하지 않습니다. 결과는 Claude Code가 저장소 코드와 직접 실행한 결과에 대조한 뒤 반영합니다. A와 C는 Codex 세션을 따로 두 개 열어 동시에 돌리면 됩니다. 쓰는 폴더가 달라 서로 겹치지 않습니다.

| 작업 | 맡길 곳 | 이유 | 새로 만드는 위치 |
| --- | --- | --- | --- |
| A. 도쿄 돔 음향 사양서와 IR WAV 내보내기 | **Codex** (세션 1) | 저장소 코드를 읽고 `node`로 IR을 만들어 검증하는 일 | `docs/ue5/audio/`, `.ue5-local/export/ir/` |
| B. UE 5.8 런타임 오디오 설계 조사 | **Antigravity** | 브라우저로 Epic 문서·엔진 소스·포럼을 찾아 정리하는 일 | `docs/ue5/audio-ue/` |
| C. 조명–재생 위치 동기화 사양서 | **Codex** (세션 2) | 큰 JS 코드를 읽고 구조를 정리하는 일 | `docs/ue5/lighting/` |
| D. 경기장 재질 설계(UE 머티리얼) | **Gemini 4 Carbon** | 파일 없이 PBR 값과 머티리얼 그래프를 설계하는 지식 작업 | 없음(답변 텍스트) |
| E. RTX 2070 QHD 60fps 렌더링 설정 | **GPT 6.2 Sol** | 파일 없이 UE 5.8 렌더링·확장성 설정을 설계하는 지식 작업 | 없음(답변 텍스트) |

돌려받을 것은 각 프롬프트 끝의 "결과 형식"에 적었습니다. 만든 파일 경로와 실행 로그 또는 출처 목록을 Claude Code에 그대로 붙여 주시면 됩니다.

현재 상태에 대한 참고:

- **웹(현재):** 음향은 `src/audio/`(Web Audio, `ConvolverNode`, 합성 IR)가, 조명은 `src/three/`(three.js)가 재생 위치를 따라갑니다.
- **UE(제안):** 같은 음향과 조명 동작을 C++ 모듈과 UE 오디오·조명으로 옮깁니다. A와 C가 그 "원본 사양"이고, B가 UE 쪽 "구현 수단"입니다.

---

## A. 도쿄 돔 음향 사양서와 IR WAV 내보내기 — Codex (세션 1)

입력: 워크트리 `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session`(이미 `npm ci` 완료).

```text
당신은 Windows PC의 로컬 저장소에서 작업합니다.
작업 폴더: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session
웹 앱 Song2Concert(React + three.js + Web Audio)를 Unreal Engine 5.8 Windows 앱으로 옮기는 중입니다.
첫 시제품은 "도쿄 돔 일반 모드 객석에서 사용자의 FLAC/WAV를 웹과 같은 도쿄 돔 음향으로 재생"입니다.

규칙
- src/, scripts/, ue5/, package.json 등 기존 파일은 절대 수정하지 마세요. 특히 src/audio/의 신호 처리 코드는 읽기만 합니다.
- 새 파일은 docs/ue5/audio/ 와 .ue5-local/export/ir/ 아래에만 만드세요.
- git commit, push, branch 변경, npm install은 하지 마세요.
- 모든 주장에는 근거 파일:줄 번호를 붙이세요. 추측이면 "추측"이라고 적으세요.

할 일 1 — 사양서 docs/ue5/audio/TOKYO_DOME_AUDIO_SPEC.md (한국어)
웹이 도쿄 돔(venue id 'dome', mode 'general')에서 사용자 파일을 재생할 때의 신호 경로를 처음부터 끝까지 적으세요.
읽을 곳: src/audio/engine.js, graph.js, impulse.js, impulse.worker.js, impulseworker.js, roomacoustics.js,
venuerooms.js, binaural.js, live.js, flac.js, bitdepth.js, useEngine.js, 그리고 src/App.jsx에서 오디오를 쓰는 부분.
반드시 포함할 것:
 1) 파일 디코드: FLAC/WAV를 어떻게 읽는지, 샘플레이트·비트깊이 처리, 재샘플링 여부
 2) 노드 그래프: 노드 순서, 각 노드의 파라미터 값(게인, 필터 주파수/Q, 지연 등), dry/wet 비율과 그 기본값
 3) IR: synthesizeIR의 입력(도쿄 돔 방 파라미터, venueSeed, 청취 위치 사용 여부), 출력 채널 수(4채널로 알려짐)와
    각 채널의 의미, 길이(5.00초로 알려짐), 샘플레이트, 정규화
 4) 4채널 IR이 스테레오 출력으로 섞이는 방식(true-stereo인지, 행렬인지)
 5) Live 모드, binaural, 좌석 위치에 따라 바뀌는 값이 있다면 무엇이 어떻게 바뀌는지
 6) 재생 위치(현재 시간)를 다른 코드(조명)에 넘기는 함수/값의 이름
 7) UE로 옮길 때 그대로 재현해야 하는 수치 목록(표)

할 일 2 — 스크립트 docs/ue5/audio/export-dome-ir.mjs
scripts/verify-ir.mjs가 node에서 synthesizeIR을 부르는 방식을 따라, 웹이 도쿄 돔 일반 모드에서 쓰는 것과 같은 IR을
만들어 .ue5-local/export/ir/ 에 저장하세요.
 - tokyo-dome-general.wav: 32-bit float, 원래 채널 수 그대로(인터리브), 웹과 같은 샘플레이트
 - 채널별 모노 WAV도 함께(tokyo-dome-general-ch0.wav …)
 - tokyo-dome-general.json: 샘플레이트, 채널 수, 길이, 채널 의미, 생성에 쓴 파라미터, 각 채널 피크/RMS,
   iranalysis.js로 잰 대역별 RT60·EDT·C80
 - 청취 위치가 IR에 영향을 준다면 A25 블록 6열 4번 좌석 (x,y,z) = (-0.02, 2.003, 138.06) m 로 만들고, 영향이 없다면 그렇다고 적으세요.
검증: node scripts/verify-ir.mjs 를 실행해 도쿄 돔 줄의 출력과 당신 스크립트가 잰 중역 RT60(약 3.72 s, 모델 3.63 s)이 같은지 확인하세요.

결과 형식(사용자에게 그대로 전달될 내용)
 1) 만든 파일 목록과 각 크기
 2) node docs/ue5/audio/export-dome-ir.mjs 와 node scripts/verify-ir.mjs 의 전체 출력
 3) 사양서의 "UE로 옮길 수치" 표를 본문에 그대로 붙여 넣기
 4) 확인하지 못한 점과 추측한 점 목록
```

---

## B. UE 5.8 런타임 오디오 설계 조사 — Antigravity

입력: 워크트리 폴더를 작업 공간으로 열고, 브라우저 사용을 허용합니다. 설치된 엔진 소스 헤더 `C:\Program Files\Epic Games\UE_5.8\Engine\Source`, `Engine\Plugins`는 읽기만 합니다.

```text
작업 폴더: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session
결과 파일: docs/ue5/audio-ue/UE58_RUNTIME_AUDIO_DESIGN.md (한국어) 하나만 새로 만드세요.
규칙: 기존 파일 수정 금지, git commit/push 금지. UE 설치 폴더 C:\Program Files\Epic Games\UE_5.8 은 읽기만 하세요.
API 이름은 설치된 엔진의 헤더(Engine\Source, Engine\Plugins)에서 실제로 찾아 경로와 함께 적으세요. 웹 자료는 브라우저로 확인하고 링크를 다세요.

Unreal Engine 5.8.4(Windows 64-bit, 패키징된 Development/Shipping 게임, C++ 프로젝트)에서 아래 기능을 만드는 가장 좋은 방법을
조사해 설계 문서로 정리해 주세요. 대상 PC는 i7-8700, RTX 2070 8GB, 출력 장치 96 kHz(엔진 기본 48 kHz)입니다.

요구사항
1. 사용자가 실행 중에 고른 로컬 FLAC/WAV(16/24/32-bit, 44.1–192 kHz, 스테레오, 길이 3–10분)를 재생한다.
   에디터 임포트가 아니라 런타임 로드다. 패키징 게임에서 쓸 수 있는 Windows 파일 열기 대화상자 방법도 포함한다.
2. 웹 버전의 도쿄 돔 잔향을 그대로 재현한다. 웹은 Web Audio ConvolverNode에 4채널 합성 IR(5초, float)을 쓴다.
   UE에서 4채널 IR 컨볼루션을 하는 방법(Synthesis 플러그인의 Convolution Reverb 서브믹스 이펙트가 4채널·true-stereo를
   지원하는지, IR을 런타임에 만든 버퍼로 넣을 수 있는지, 지연과 CPU 비용)과 대안(직접 구현한 분할 FFT 컨볼루션을
   USoundSubmix 이펙트나 ISoundGenerator로)을 비교한다.
3. 재생 위치를 프레임마다 정확히(목표 오차 ±5 ms 이내) 읽어 조명을 맞춘다. UAudioComponent의 재생 진행 이벤트,
   Quartz 클럭, 오디오 렌더 스레드 콜백 기반 시계, 출력 지연 보정 방법을 비교한다. 일시정지·재개·탐색 후에도 맞아야 한다.
4. 메모리: 10분 192 kHz 스테레오 파일을 통째로 디코드할지 스트리밍할지.

각 방법마다 적을 것
- 사용하는 UE 5.8 클래스·함수·모듈 이름(정확한 철자), 필요한 플러그인, Build.cs 의존성
- 서드파티 라이브러리(dr_flac, dr_wav, libFLAC, RuntimeAudioImporter 등)의 라이선스와 UE 통합 난이도
- 지연, CPU 비용, 위험 요소, UE 5.4–5.8 사이의 API 변경
- 근거: 설치된 엔진의 헤더 경로와 줄 번호, Epic 공식 문서·포럼 링크. 확실하지 않으면 "미확인"이라고 적을 것

결과 형식(사용자에게 그대로 전달될 내용)
1) 파일 경로와 크기 2) 권장 구조 한 가지(구성 요소 다이어그램을 텍스트로) 3) 방법 비교표
4) 최소 C++ 코드 골격(헤더/소스 각 파일 이름 포함, 문서 안에만 쓰고 프로젝트에 파일로 만들지 말 것)
5) 검증 계획(재생 위치 오차를 어떻게 측정할지) 6) 출처 목록 7) 미확인 항목 목록
```

---

## C. 조명–재생 위치 동기화 사양서 — Codex (세션 2)

입력: 워크트리 `C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session`.

```text
작업 폴더: C:\Users\ljwoo\Downloads\Song2Concert\.worktrees\ue5-first-session
웹 앱 Song2Concert의 도쿄 돔 공연 조명이 "곡 재생 위치"에 맞춰 어떻게 움직이는지 Unreal Engine 5.8로 옮기기 위한
사양서를 한국어로 작성하세요. 결과 파일은 docs/ue5/lighting/LIGHT_SYNC_SPEC.md 하나입니다.

규칙: 기존 파일은 수정하지 말고 위 파일만 새로 만드세요. git commit/push 금지. 모든 설명에 근거 파일:줄 번호를 붙이세요.

읽을 곳: src/three/stage.js(특히 songClock, beat, cue, chase, pal 등 재생 위치를 쓰는 부분), src/three/beat.js,
src/three/songmap.js, src/three/songmap.worker.js, src/songMap.js, src/three/show.js, src/three/concert-production.js,
src/three/rig.js, src/lightDesk.js, src/components/LightPanel.jsx, src/three/venues/dome.js 와 dome-stand-lights.js.

반드시 포함할 것
1) 재생 위치 → 조명까지의 데이터 흐름: 시계의 출처(오디오 컨텍스트 시간인지), 일시정지·탐색 시 처리
2) 곡 분석(songmap): 입력(오디오 버퍼?), 출력 데이터 구조(섹션 종류 chorus/post/bridge 등, 비트, 에너지, peaks)와 계산 방법
3) 큐/씬/체이스 로직: 상태 변수, 전환 시간(예: 2초 easing), 비트 기준 스텝 길이, 섹션별 동작 표
4) 도쿄 돔에서 실제로 움직이는 조명 목록: 종류(빔, 워시, 스트로브, 객석 하우스 라이트, 응원봉/폰 불빛 등), 개수, 위치,
   색 팔레트(a,b,c,d), 세기, 각 파라미터가 어떤 값으로 구동되는지
5) 하우스 라이트(house) 값이 언제 어떻게 변하는지
6) UE 구현 제안: 각 요소를 UE의 무엇(Light 액터, DMX/Sequencer, Niagara, 머티리얼 파라미터 컬렉션 등)으로 옮기면 좋을지,
   재생 위치를 입력으로 받는 결정적 함수로 만들 수 있는 부분과 상태가 필요한 부분의 구분

결과 형식
1) 파일 경로와 크기 2) 위 1)–6)의 요약(각 5줄 이내) 3) 확인하지 못한 점 목록
```

---

## D. 경기장 재질 설계(UE 머티리얼) — Gemini 4 Carbon

입력: 없음. 아래 프롬프트만 붙여 넣으면 됩니다. 답변 전체를 그대로 돌려주세요.

```text
Unreal Engine 5.8.4(Windows, DX12 SM6, Lumen GI·반사, Nanite, Virtual Shadow Maps)로 도쿄 돔(Tokyo Dome, 1988년 개장, 공기막 지붕 실내 야구장)
콘서트 장면을 사진처럼 사실적으로 만들려 합니다. 기하는 이미 있고, 모든 메시는 단순한 단색/정점 컬러 재질입니다.
목표 장비는 RTX 2070 8GB, 2560x1440 60fps라서 재질 비용도 아껴야 합니다.

다음 표면마다 사실적인 UE 머티리얼을 설계해 주세요.
1) 관중석 플라스틱 좌석(파란색 계열 6톤을 정점 컬러로 받음, 사출 성형 폴리프로필렌, 약간의 마모)
2) 스탠드 콘크리트 단과 통로(밝은 중성 회색, 노출 콘크리트, 발자국 마모)
3) 공기막 지붕 안쪽(유리섬유 테플론 막, 따뜻한 회백색, 케이블 격자, 빛이 비침)
4) 필드 위 콘서트용 고무 바닥 시트, 5) 펜스·난간(무광 회색 도장 금속, 스테인리스 원형 난간),
6) 외야 대형 LED 전광판(꺼짐/켜짐), 7) 무대 트러스(알루미늄), 8) 검은 무대 바닥과 스피커 그릴 천.

각 표면마다 적을 것
- Base Color(sRGB 값과 선형 값), Roughness, Metallic, Specular, 필요하면 Subsurface/Two-Sided/Translucency와 그 이유
- 텍스처 없이 노이즈·월드 좌표로 만드는 디테일(매크로 변화, 마모, 먼지)의 머티리얼 노드 구성(노드 이름은 UE 5.8 철자 그대로)
- 정점 컬러를 받는 경우 곱하는 방식과 sRGB/선형 주의점
- 마스터 머티리얼 1–3개로 통합하는 방법(Static Switch, Material Instance 파라미터 목록)과 셰이더 명령 수 대략치
- 실제 사진에서 확인할 수 있는 특징(색, 반사, 오염)과 그 근거. 모르면 "추정"이라고 적을 것

결과 형식: 1) 표면별 PBR 값 표 2) 마스터 머티리얼 설계(파라미터 이름·기본값·범위) 3) 노드 그래프를 텍스트로 4) 성능 주의점 5) 추정한 항목 목록
```

---

## E. RTX 2070 QHD 60fps 렌더링 설정 — GPT 6.2 Sol

입력: 없음. 아래 프롬프트만 붙여 넣으면 됩니다. 답변 전체를 그대로 돌려주세요.

```text
Unreal Engine 5.8.4 Windows 패키지 게임(DX12, SM6)의 렌더링 설정을 설계해 주세요.
목표: i7-8700(6코어 12스레드), RTX 2070 8GB(Turing, 하드웨어 레이트레이싱 있음, DLSS 2 지원), 2560x1440에서 60fps 이상, 화면 품질(사실감) 최우선.

장면: 도쿄 돔 내부 콘서트. 관객석 시점, 카메라는 거의 고정(좌석에서 걷기 정도).
- 정적 기하: 스탠드 구조물 약 100만 삼각형(메시 200개), 인스턴스 약 7만 개(좌석 39,177개 + 필드 의자 19,172개 + 기타)·약 400만 삼각형, 대부분 Nanite 가능
- 지붕은 커다란 반투명에 가까운 막, 실내 공간 지름 약 200m, 높이 약 60m
- 조명: 공연 무빙 라이트·빔 수십~수백 개가 음악에 맞춰 움직임(색·세기·방향이 매 프레임 바뀜), 하우스 라이트는 공연 중 꺼짐
- 관객 응원봉 약 4.5만 개의 작은 발광점(색이 음악에 맞춰 바뀜), 연무(헤이즈)와 빔의 볼류메트릭
- 현재 웹 버전은 같은 PC에서 QHD 1fps 미만이라 기준선은 없음

다음을 적어 주세요(UE 5.8 콘솔 변수·프로젝트 설정 이름은 정확한 철자로).
1) GI·반사: Lumen(소프트웨어/하드웨어 RT, 표면 캐시, 최종 수집 품질) vs 대안, 움직이는 조명이 많은 장면에서의 선택과 이유
2) 그림자: Virtual Shadow Maps 설정과 수백 개 움직이는 스포트라이트의 그림자 정책(어떤 조명만 그림자를 낼지)
3) 수백 개 빔·볼류메트릭 포그 비용을 줄이는 방법(Volumetric Fog 해상도, 라이트 함수, 빔을 메시/파티클로 대체 등)
4) 4.5만 발광점: Niagara GPU 스프라이트 vs 인스턴스 메시 vs 머티리얼 트릭, 각 비용
5) 업스케일링: TSR vs DLSS(UE 5.8용 플러그인 상태), 내부 해상도 비율 제안
6) Nanite·HISM·인스턴스 컬링, HLOD/World Partition 필요 여부
7) 확장성 단계(Epic/High/Medium)별 콘솔 변수 묶음을 DefaultScalability.ini 형식 예시로
8) 측정 방법: stat gpu, ProfileGPU, Unreal Insights, PresentMon으로 무엇을 보고 어떤 순서로 줄일지

결과 형식: 1) 권장 구성 요약 2) DefaultEngine.ini / DefaultScalability.ini 예시 블록 3) 예상 GPU 시간 예산표(ms) 4) 위험 요소 5) 확신 없는 항목 목록("미확인")
```