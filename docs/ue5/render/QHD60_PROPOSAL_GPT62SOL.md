# RTX 2070 QHD 60fps 렌더링 설정 제안 (GPT 6.2 Sol, 작업 E)

2026-11-23 수신. 아래 원문은 **검증 전 제안**이다. Claude Code가 확인한 내용은 다음과 같다.

| 확인 | 결과 |
| --- | --- |
| 제안한 콘솔 변수가 설치된 UE 5.8.4에 있는가 | 10개 모두 있다. `r.Shadow.Virtual.ResolutionLodBiasLocal`(`BaseScalability.ini:149`), `...LocalMoving`(150), `r.Lumen.DiffuseIndirect.Allow`(323), `r.Lumen.Reflections.Allow`(517), `r.VolumetricFog.GridPixelSize`(214), `r.VolumetricFog.GridSizeZ`(215), `r.SSR.Quality`(515), `r.Lumen.ScreenProbeGather.DownsampleFactor`(389). `r.ReflectionMethod`와 `r.DynamicGlobalIlluminationMethod`는 `Renderer/Private/IndirectLightRendering.cpp`에 있다 |
| GPU 예산표 | 실측이 아닌 배분 목표다. 아직 측정하지 않았다 |
| DLSS 플러그인 | 설치·패키징하지 않았다. 미확인 |

적용 방침: 렌더링 설정은 도쿄 돔 장면과 조명이 들어간 뒤 패키지에서 `stat gpu`, `ProfileGPU`, PresentMon으로 측정하면서 하나씩 적용한다. 측정 없이 ini를 일괄 반영하지 않는다.

---

## 1) 권장 구성 요약

RTX 2070용 기본값은 **커스텀 High: Nanite + VSM + 소프트웨어 Lumen GI + SSR + DLSS Super Resolution Quality**로 시작한다. 좌석의 삼각형 수부터 줄이기보다, **동시에 화면을 덮는 무빙 라이트와 그림자, 헤이즈에 주입되는 광원 수를 제한**하는 편이 공연의 사실감을 더 잘 보존한다. QHD 60fps는 목표이지 예측 결과가 아니다. 웹 버전의 1fps 미만 수치는 UE 패키지의 프레임 시간 추정에 쓰지 않는다. UE 5.8.4는 Epic이 공개한 핫픽스이며, NVIDIA는 UE 5.8용 DLSS 플러그인을 공식 배포한다.

### GI·반사

- **High: 소프트웨어 Lumen GI + SSR.** 객석과 스탠드에 번지는 무대 색은 살리고, 화면 전체의 Lumen 반사는 기본값에서 뺀다. SSR이 놓치는 화면 밖 반사는 재질별로 확인하고, 필요한 곳에만 정적 Reflection Capture를 보조로 쓴다. 캡처는 현재 공연 큐를 반영하지 않으므로 어두운 공연 상태에 맞춘다. **Epic 단계에서만 Lumen 반사**를 A/B 비교한다.
- **최종 수집은 High 기본값부터.** `Final Gather Quality`를 처음부터 높이지 않는다. `r.Lumen.ScreenProbeGather.DownsampleFactor`는 낮출수록 비용이 늘어난다. 어두운 좌석의 노이즈가 문제인지, 색이 바뀌는 큐에서 간접광 응답이 늦는 것이 문제인지 먼저 구분한다. 후자라면 `Lumen Scene Lighting Update Speed`와 `Final Gather Lighting Update Speed`를 시험한다. **Surface Cache 시각화**로 누락을 찾고 큰 구조물은 분할한다. 지붕의 차광은 얇은 반투명 외피에 맡기지 말고 두께 있는 차광 구조를 분리한다.
- **하드웨어 RT는 별도 비교 빌드.** RT 씬의 인스턴스 수, 가속 구조 비용, VRAM을 측정한다. 먼저 **Surface Cache** 조명 모드로 비교한다. 소프트웨어 경로가 예산 안에서 재현하지 못하면, **Lumen을 끄고 큐에 연동한 무그림자 필 라이트 + SSR/정적 캡처**로 전환한다.

### 그림자·헤이즈·빔

| 부류 | High 시작 정책 |
|---|---|
| **주연광** | 동시에 **2–4개**만 `Cast Shadows`. 이 중 **0–2개**만 `Cast Volumetric Shadow` |
| **표면 보조광** | 감쇠 반경과 콘 각도를 제한한 무그림자 스폿. 표면만 비출 때는 `Volumetric Scattering Intensity` 0. 포그 주입은 주연광 포함 **4–8개**부터 시험 |
| **나머지 연출 빔** | 실제 라이트 대신 깊이 페이드가 있는 저폴리 콘 메시 또는 Niagara 빔. 색·세기·방향은 같은 큐 데이터로 구동 |

`Light Function`은 고보 패턴이 중요한 일부 조명에만 쓴다. 포그 그리드는 `r.VolumetricFog.GridPixelSize`를 높이고 `r.VolumetricFog.GridSizeZ`를 낮추면 거칠어진다. `Exponential Height Fog`의 `View Distance`는 빔을 포그로 보여야 하는 거리에 맞춘다. 빠른 스윕과 스트로브는 메시 빔으로 분리한다. 카메라 가까이에서 화면을 크게 덮는 메시 빔의 투명 오버드로는 별도로 측정한다.

### 응원봉·업스케일링·기하

| 항목 | 권장안 |
|---|---|
| **응원봉 4.5만 개** | 먼 좌석은 머티리얼 패턴, 중간 거리는 섹터별 ISM 불투명 Unlit 발광 메시, 가까이서 독립적으로 흔들리는 소수만 Niagara GPU 스프라이트. 인스턴스 데이터에 시드·색 그룹, 곡 시간·팔레트는 전역 파라미터. 4.5만 개를 CPU에서 매 프레임 갱신하거나 실제 광원으로 만들지 않는다 |
| **QHD 업스케일링** | DLSS SR Quality(약 67%, 약 1707×960)부터, 미달 시 Balanced(약 58%). TSR 폴백도 67%부터. 프레임 생성은 판정에서 제외 |
| **Nanite·ISM·HISM** | 스탠드와 불투명 좌석은 Nanite + 섹터별 ISM부터. 돔 전체를 한 컴포넌트로 묶거나 좌석마다 Actor를 만들지 않는다. 비-Nanite 소품은 ISM과 HISM을 패키지에서 비교. World Partition/HLOD는 처음에는 제외 |

## 2) ini 예시 (제안값)

`Config/DefaultEngine.ini`

```ini
[/Script/WindowsTargetPlatform.WindowsTargetSettings]
DefaultGraphicsRHI=DefaultGraphicsRHI_DX12
+D3D12TargetedShaderFormats=PCD3D_SM6

[/Script/Engine.RendererSettings]
r.Nanite.ProjectEnabled=1
r.Shadow.Virtual.Enable=1
r.DynamicGlobalIlluminationMethod=1
r.ReflectionMethod=2
r.GenerateMeshDistanceFields=1
r.RayTracing=0
r.Lumen.HardwareRayTracing=0
r.AntiAliasingMethod=4
```

`Config/DefaultScalability.ini`

```ini
; Epic
[GlobalIlluminationQuality@3]
r.Lumen.DiffuseIndirect.Allow=1
[ReflectionQuality@3]
r.Lumen.Reflections.Allow=1
r.SSR.Quality=3
[ShadowQuality@3]
r.Shadow.Virtual.ResolutionLodBiasLocal=0
r.Shadow.Virtual.ResolutionLodBiasLocalMoving=1
r.VolumetricFog=1
r.VolumetricFog.GridPixelSize=8
r.VolumetricFog.GridSizeZ=96

; High — target preset
[GlobalIlluminationQuality@2]
r.Lumen.DiffuseIndirect.Allow=1
[ReflectionQuality@2]
r.Lumen.Reflections.Allow=0
r.SSR.Quality=2
[ShadowQuality@2]
r.Shadow.Virtual.ResolutionLodBiasLocal=1
r.Shadow.Virtual.ResolutionLodBiasLocalMoving=2
r.VolumetricFog=1
r.VolumetricFog.GridPixelSize=12
r.VolumetricFog.GridSizeZ=64

; Medium — cue-driven fill lights instead of Lumen GI
[GlobalIlluminationQuality@1]
r.Lumen.DiffuseIndirect.Allow=0
[ReflectionQuality@1]
r.Lumen.Reflections.Allow=0
r.SSR.Quality=1
[ShadowQuality@1]
r.Shadow.Virtual.ResolutionLodBiasLocal=2
r.Shadow.Virtual.ResolutionLodBiasLocalMoving=3
r.VolumetricFog=1
r.VolumetricFog.GridPixelSize=16
r.VolumetricFog.GridSizeZ=48
```

`r.Lumen.Reflections.Allow=1`은 Lumen 반사를 허용할 뿐 `r.ReflectionMethod`를 바꾸지 않는다. 반사 방식은 프리셋 적용 코드나 Post Process Volume에서 전환한다(Epic은 Lumen, High/Medium은 SSR). TSR 비율과 DLSS 모드가 동시에 해상도를 강제하지 않게 한다. 조명 개수 제한은 ini가 아니라 공연 큐 컨트롤러에서 구현한다.

## 3) GPU 시간 배분 목표 (QHD, High, DLSS Quality, 최악 큐)

| 구간 | 목표 상한 |
|---|---:|
| Nanite/깊이/Base Pass·불투명 재질 | 3.0 ms |
| VSM 페이지 렌더링 + 그림자 투영 | 2.0 ms |
| 그림자를 뺀 직접광 | 1.6 ms |
| 소프트웨어 Lumen GI | 2.5 ms |
| SSR | 0.6 ms |
| 볼류메트릭 포그 | 1.3 ms |
| 빔·응원봉 FX/투명 패스 | 1.1 ms |
| 업스케일·후처리·UI | 2.4 ms |
| **합계** | **14.5 ms** (16.67 ms까지 여유 2.17 ms) |

## 4) 측정 순서와 위험 요소

1. Development Win64 패키지에서 같은 카메라 경로와 음악 큐를 재생하는 재현 테스트를 먼저 만든다. 최대 동시 점등·교차 빔·스트로브를 포함한다. 최초 실행(셰이더/PSO 스파이크)과 워밍업 후 실행을 분리하고, 분석 때는 VSync와 프레임 제한을 끈다.
2. `stat gpu`로 큰 비용을 찾고 `ProfileGPU`로 최악 구간을 분해한다. VSM이 비싸면 캐시 시각화로 페이지 재렌더링인지 확인한다.
3. Unreal Insights로 Game/Render/RHI 스레드와 스파이크를, PresentMon으로 p95/p99 프레임 간격과 GPU Busy를 본다. 합격 기준은 워밍업 후 최악 큐의 p99 프레임 간격 16.67 ms 이하다.
4. 한 번에 한 항목만 줄인다. GPU 병목이면 보조광 그림자 → 포그 주입 광원 → 빔·응원봉 오버드로 → 포그 거리/그리드 → GI·반사 → 업스케일 비율 순서다. CPU 병목이면 Tick과 인스턴스 데이터 갱신부터 줄인다. VRAM은 별도로 추적한다.

## 5) 미확인 (원문 그대로)

- RTX 2070/i7-8700 실측: p99, VRAM 피크, 동시 점등 한도, HWRT와 소프트웨어 RT의 상대 비용
- 5.8.4에서의 설정 적용: 일부 CVar 공개 레퍼런스는 5.9 문서다. 설치된 `BaseScalability.ini`와 Development 콘솔의 실제 값을 대조할 것
- DLSS 플러그인·드라이버·UE 5.8.4 Shipping Win64 조합의 로드 성공과 실제 입력 해상도
- 고보의 포그 투영, 지붕 차광과 누광, 원거리 응원봉의 시간적 안정성
