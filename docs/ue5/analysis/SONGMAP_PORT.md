# Song2Concert — `songmap.js` UE 5.8 C++ 이식 및 수치 검증 보고서

- **기준 웹 코드**: `src/three/songmap.js` (1–847줄), `src/three/songmap.worker.js` (1–12줄), `src/songMap.js` (45–60줄)
- **계약 사양**: `docs/ue5/lighting/LIGHT_SYNC_SPEC.md` §2
- **C++ 구현**:
  - 엔진 독립 코어 (표준 C++20): `ue5/Source/Song2Concert/Private/Analysis/S2CSongMapCore.h`, `S2CSongMapCore.cpp`
  - UE 5.8 래퍼 / Blueprint API: `ue5/Source/Song2Concert/Public/Analysis/S2CSongMap.h`, `Private/Analysis/S2CSongMap.cpp`
  - 자동화 테스트: `ue5/Source/Song2Concert/Private/Analysis/Tests/S2CSongMapAutomationTest.cpp`
- **검증 하니스 및 테스트 벡터**:
  - 벡터 생성기 (Node.js): `docs/ue5/analysis/make-songmap-vectors.mjs` → `docs/ue5/analysis/vectors/*.raw`, `*.json`
  - 독립 비교 하니스 (MSVC 14.44 C++20): `docs/ue5/analysis/songmap_compare.cpp`

---

## 1. 아키텍처 요약

1. **엔진 독립 코어 (`S2CSongMapCore`)**: UE 헤더 없이 순수 표준 C++20(`<vector>`, `<cmath>`, `<algorithm>`, `<string>`)만 사용합니다. JS TypedArray(`Float32Array`, `Float64Array`, `Int32Array`, `Int8Array`, `Uint8Array`)의 저장 정밀도와 연산 중간값(`double`), `Math.round`/`Math.floor`/`toFixed` 반올림 규칙, 안정 정렬(`std::stable_sort`)을 웹과 동일하게 맞춰 수치 편차 `0.0000`을 달성했습니다.
2. **UE 래퍼 (`US2CSongMapLibrary`, `FS2CSongMap`, `FS2CSongSection`)**: `BlueprintType` 구조체와 `BlueprintCallable`/`BlueprintPure` 함수로 코어를 감싸며, 게임 내 `Audio/` 모듈의 22,050 Hz 모노 PCM 출력(`US2CAudioSubsystem::GetAnalysisPcm`)이나 백그라운드 태스크에서 바로 호출할 수 있습니다.
3. **1024슬라이스 파형 피크 (`ComputeWaveformPeaks`)**: 웹에서는 메인 스레드 `src/songMap.js:45-60`에서 계산해 Worker 결과에 병합합니다. UE C++ 래퍼 `US2CSongMapLibrary::AnalyzeSong`은 별도 호출 없이도 `FS2CSongMap.Peaks`를 함께 채워줍니다.

---

## 2. 단계별 대응표 (웹 ↔ UE 5.8 C++)

| 분석 단계 | 웹 원본 (`파일:줄`) | C++ 코어 (`S2CSongMapCore`) | UE 래퍼 (`S2CSongMap`) | 구현 요약 및 상수 일치 |
| --- | --- | --- | --- | --- |
| 상수 및 클램프 | `src/three/songmap.js:29, 89-90, 762` | `S2CSongMapCore.h:12-17`, `S2CSongMapCore.cpp:19-43, 192-193` | `S2CSongMap.h` | `N_MEL=48`, `N_MFCC=13`, `DEFAULTS={0.5, 1, 0.6}`, `JsRoundToInt` / `RoundFixed` |
| FFT 계획 및 실행 | `src/three/songmap.js:33-65` | `S2CSongMapCore.cpp:48-126` (`FFftPlan`, `MakeFftPlan`, `RunFft`) | - | Radix-2 Cooley-Tukey DIT FFT, `Float64Array` 회전인자 일치 |
| Mel 필터뱅크 | `src/three/songmap.js:67-87` | `S2CSongMapCore.cpp:129-189` (`HzToMel`, `MelToHz`, `BuildMelBank`) | - | O'Shaughnessy Mel 스케일, `30 Hz ~ min(8000, sr/2)`, 에너지 정규화 가중치 |
| 스펙트럼 / 크로마 / RMS | `src/three/songmap.js:92-136` | `S2CSongMapCore.cpp:207-310` (`ComputeSpectrum`) | - | `sr>=20000`일 때 `n=2048, hop=512` Hann 창, `55..2000 Hz` 12음급 가중, `-80 dB` 바닥 |
| 온셋 플럭스 & Detrend | `src/three/songmap.js:140-175` | `S2CSongMapCore.cpp:315-395` (`Detrend`, `ComputeOnsets`) | - | `all`(0..48), `low`(0..6), `mid`(14..29) 양의 Mel 플럭스 + `±round(fps)` 이동평균 제거 및 표준화 |
| 템포 주기 추정 | `src/three/songmap.js:181-209` | `S2CSongMapCore.cpp:400-467` (`EstimateTempoPeriod`) | - | `[0.25, 0.5, 0.25]` 스무딩, 55–200 BPM 자기상관 + 115 BPM 로그정규 사전확률 + `>165 BPM` 반감 + 포물선 보간 |
| 비트 추적 (DP) | `src/three/songmap.js:211-250` | `S2CSongMapCore.cpp:470-569` (`TrackBeats`) | `FS2CSongMap::Beats` | 가우시안 로컬 온셋 + Ellis 2007 DP (`tight=100`), 중앙값 기반 종료점, 양끝 무음 트리밍 |
| 비트 동기화 & 표준화 | `src/three/songmap.js:254-278` | `S2CSongMapCore.cpp:574-644` (`CosSim`, `SyncToBeats`, `ZScore`) | - | 비트 구간별 크로마 평균 (`Float32Array` 누적 정밀도 유지) |
| 마디 첫 박 (4상태 Viterbi) | `src/three/songmap.js:283-315` | `S2CSongMapCore.cpp:647-800` (`Sum2Chroma`, `TrackDownbeats`) | `FS2CSongMap::Downbeats` | `near(kick)`, `near(snare)`, 1박/2박 화성 변화 + 2/3박 단축 마디 페널티 `-6` |
| MFCC & 마디 특징 | `src/three/songmap.js:319-362` | `S2CSongMapCore.cpp:805-938` (`ComputeMfcc`, `ComputeBarFeatures`) | `FS2CSongSection::Bar/Bars` | 마디별 4박 정규화 크로마(48), 평균 MFCC(13), `loud`, `low`, `high`, `busy` |
| 마디 유사도 행렬 (`H`, `T`) | `src/three/songmap.js:367-400` | `S2CSongMapCore.cpp:941-1064` (`ComputeSimilarity`) | - | 12키 순환 시프트 최대 코사인(`P_KEY=0.97`), 음색+음량(×1.5)+밀도 가우시안 거리 |
| 경계 노벨티 & 격자 DP | `src/three/songmap.js:406-506` | `S2CSongMapCore.cpp:1069-1355` (`Checker`, `RepeatEdges`, `ComputeBoundaries`) | `FS2CSongSection::Start/End` | Foote 체커보드(`W=4,2`), Serra 상호 k-NN lag 반복 에지, 4마디 위상 격자 DP (`maxLen=32`) |
| 유사 구간 병합·군집화 | `src/three/songmap.js:512-547` | `S2CSongMapCore.cpp:1362-1462` (`SegSim`, `ClusterSegments`) | `FS2CSongSection::Group` | 0.7·H + 0.3·T 슬라이딩 유사도, 평균연결 계층 군집화 (`th=0.6`), 최초 마디순 그룹 번호 |
| 반복 마스크 & 섹션 명명 | `src/three/songmap.js:550-753` | `S2CSongMapCore.cpp:1465-2169` (`RepeatedBars`, `NameSections`) | `FS2CSongSection::Kind/Role/bFinal` | 11개 역할(`intro`, `verse`, `pre`, `chorus`, `post`, `interlude`, `dance`, `bridge`, `solo`, `break`, `outro`) 분류 |
| `LIGHT` 4상태 매핑 | `src/three/songmap.js:758` | `S2CSongMapCore.cpp:2173-2192` (`MapRoleToLight`) | `S2CSongMap.cpp:68-91` (`GetLightStateForRole`, `GetLightRoleMapping`) | `{intro/break/outro -> break, verse/interlude -> verse, pre -> pre, chorus/post/dance/bridge/solo -> chorus}` |
| 통합 엔트리 · 축약 · 킥 · 에너지 | `src/three/songmap.js:764-846` | `S2CSongMapCore.cpp:2232-2466` (`AnalyzeSong`) | `S2CSongMap.cpp:5-66` | `nf<64`, `beats<16`, `nb<8` 축약 폴백, `kicks`(>=1.2, ±0.1s 피크, 0.18s 최소간격), 10~95백분위 비트 에너지 |
| 1024 파형 피크 | `src/songMap.js:45-60` | `S2CSongMapCore.cpp:2195-2229` (`ComputeWaveformPeaks`) | `S2CSongMap.cpp:93-100` | 1024슬라이스 최대 절댓값 정규화 (`floor = 1e-6`) |

---

## 3. 수치 비교 결과 (`make-songmap-vectors.mjs` vs `songmap_compare.exe`)

모든 벡터는 22,050 Hz 모노 `Float32Array` 합성 신호이며, 허용 기준은 `bpm` 소수 둘째 자리 일치(`|diff| < 1e-4`), `beats`/`downbeats`/`kicks`/섹션 경계 개수 일치 및 `|diff| ≤ 1 ms`, `energy` `|diff| ≤ 1e-3`, 섹션 `role`/`light`/`group`/`final` 완전 일치, `peaks` `|diff| ≤ 1e-5`입니다.

| 벡터 이름 | 길이 (`dur`) | Web vs C++ `bpm` | `beats` (개수 / 최대오차) | `downbeats` (개수 / 최대오차) | `kicks` (개수 / 최대오차) | `energy` 최대오차 | `sections` (개수 · 메타 · 경계최대오차) | `peaks` 최대오차 | C++ 실행시간 | 판정 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `01_120bpm_kick_snare` | 48.000 s | `119.91` / `119.91` (`0.000000`) | 95 / 95 (`0.0000 ms`) | 23 / 23 (`0.0000 ms`) | 90 / 90 (`0.0000 ms`) | `0.000000` | 2 (`EXACT`, `0.0000 ms`) | `0.00000000` | 263.22 ms | **PASS** |
| `02_93bpm_swing` | 51.613 s | `92.89` / `92.89` (`0.000000`) | 80 / 80 (`0.0000 ms`) | 20 / 20 (`0.0000 ms`) | 98 / 98 (`0.0000 ms`) | `0.000000` | 2 (`EXACT`, `0.0000 ms`) | `0.00000000` | 212.04 ms | **PASS** |
| `03_pop_structure_sections` | 142.500 s | `128.19` / `128.19` (`0.000000`) | 258 / 258 (`0.0000 ms`) | 66 / 66 (`0.0000 ms`) | 232 / 232 (`0.0000 ms`) | `0.000000` | 8 (`EXACT`, `0.0000 ms`) | `0.00000000` | 514.56 ms | **PASS** |
| `04_short_silence_fallback` | 1.000 s | `0.00` / `0.00` (`0.000000`) | 0 / 0 (`0.0000 ms`) | 0 / 0 (`0.0000 ms`) | 0 / 0 (`0.0000 ms`) | `0.000000` | 1 (`EXACT`, `0.0000 ms`) | `0.00000000` | 2.92 ms | **PASS** |
| `05_140bpm_4min` | 240.000 s | `69.97` / `69.97` (`0.000000`) | 240 / 240 (`0.0000 ms`) | 60 / 60 (`0.0000 ms`) | 476 / 476 (`0.0000 ms`) | `0.000000` | 7 (`EXACT`, `0.0000 ms`) | `0.00000000` | 877.96 ms | **PASS** |
| `06_short_6sec_fallback` | 6.000 s | `0.00` / `0.00` (`0.000000`) | 0 / 0 (`0.0000 ms`) | 0 / 0 (`0.0000 ms`) | 0 / 0 (`0.0000 ms`) | `0.000000` | 1 (`EXACT`, `0.0000 ms`) | `0.00000000` | 19.19 ms | **PASS** |

> 참고: `05_140bpm_4min`은 140 BPM 합성 곡에서 웹 `analyzeSong()` 자체가 하프타임 옥타브(`69.97 BPM`)를 선택한 케이스이며, C++ 구현도 완전히 동일하게 `69.97 BPM`·`240 beats`·`60 downbeats`·`7 sections [intro,chorus,verse,pre,chorus,bridge,chorus]`를 오차 `0.0000`으로 재현했습니다.

---

## 4. UE 5.8 빌드 및 자동화 테스트 상태

- **UE 게임 타깃 빌드 (`Song2Concert Win64 Development`)**: `Build.bat` 통과 (`Result: Succeeded`, `Song2Concert.exe` 생성, 97.94초). `S2CSongMapCore.cpp`, `S2CSongMap.cpp`, `S2CSongMapAutomationTest.cpp` 모두 경고/오류 없이 컴파일되었습니다.
- **UE 에디터 타깃 및 `Song2Concert.Analysis.SongMapVectors` 자동화 테스트**:
  - `Analysis/` 파일들(`Module.Song2Concert.gen.cpp`, `S2CSongMap.cpp`, `S2CSongMapCore.cpp`, `S2CSongMapAutomationTest.cpp`) 자체는 에디터 타깃에서도 컴파일 성공했습니다.
  - 단, 동일 모듈 내 병렬 작업 중인 `Show/`(`S2CShowDirector.h` 선언만 존재하고 `.cpp` 미생성 상태)와 `Audio/`(`UnrealEditor-Song2Concert.dll` 모듈러 링크 시 엔진 미익스포트 소멸자 `Audio::FConvolutionReverb::~FConvolutionReverb` LNK2019) 때문에 에디터 DLL 링크가 차단되어 `UnrealEditor-Cmd.exe` 기반 UE 내 자동화 테스트 실행은 현재 보류(미확인) 상태입니다.

---

## 5. 남은 차이 및 주의사항

1. **`FS2CSongMap` 32비트 `float` 표현 정밀도 (UE Blueprint 호환용)**:
   - 엔진 독립 코어 `S2CSongMapCore::FSongMapResult`는 JS `Number`와 동일한 `double`을 사용하여 `songmap_compare.exe`에서 `0.0000` 일치를 보입니다.
   - UE 래퍼 `FS2CSongMap` / `FS2CSongSection` (`S2CSongMap.h`)은 블루프린트/머티리얼/나이아가라 연동 편의를 위해 `float` 필드를 노출합니다. 240초 곡 기준 IEEE-754 `float` 표현 오차는 `~7.6e-6 s (0.0076 ms)`로 요구 허용치 `±1 ms`보다 100배 이상 작습니다.
2. **섹션 필드 이름(`Kind` vs `Role`) 및 축약 경로(`bHasBarRange`)**:
   - 웹 출력 필드명은 `role`이며, UE 설계 요구사항의 `Kind` 명명과 모두 호환되도록 `FS2CSongSection`에 `Kind`와 `Role` 둘 다 동일한 값(`"intro"`, `"verse"` 등)으로 채워 넣었습니다.
   - 웹의 축약 경로(`songmap.js:768`)에서는 `bar`/`bars` 속성이 생략되므로 `bHasBarRange = false` 플래그로 구분할 수 있게 했습니다.
3. **표준 `Math.round` / 정렬 안정성 / 음수 0 처리**:
   - C++ `std::round`와 JS `Math.round`는 음수 반정수(`-0.5 -> -0` vs `-1`) 및 양/음 `toFixed` 반올림 방향에 미묘한 차이가 있을 수 있어 `JsRoundToInt` (`floor(x + 0.5)`)와 `RoundFixed`를 별도 구현했고, 모든 `.sort()`는 `std::stable_sort`로 대체해 동률 입력에서의 순서 의존 차이를 원천 차단했습니다.
4. **부동소수점 반올림 모드**:
   - MSVC `songmap_compare`는 `/fp:precise`로 빌드했으며, Unreal Build Tool 기본 설정에서도 FMA/fast-math가 활성화되지 않으면 동일하지만 컴파일러 플래그에 따른 극미세 ULP 차이가 임계값 부근의 DP 선택을 바꿀 가능성은 장시간 실음원 대규모 테스트 전까지 일부 **미확인**입니다(현재 합성 6종 벡터에서는 ULP 차이 포함 0.0000 완전 일치).
