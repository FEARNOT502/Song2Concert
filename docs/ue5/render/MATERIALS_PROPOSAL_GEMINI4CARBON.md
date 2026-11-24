# 도쿄 돔 재질 설계 제안 (Gemini 4 Carbon, 작업 D)

2026-11-23 수신. 아래는 원문의 핵심을 정리한 **검증 전 제안**이다. 재질 다듬기 단계에서 참고값으로 쓴다.

## Claude Code 검증 메모

| 원문 주장 | 판정 | 근거 |
| --- | --- | --- |
| "UE의 `VertexColor` 노드는 sRGB 디코딩 없이 읽으므로 `bVertexColorIsSRGB`로 2.2 감마를 적용하라" | **이 프로젝트에는 적용하지 않음** | glTF `COLOR_0`(선형) → Interchange → `M_VertexColorPBR`에서 BaseColor 버퍼가 원본 선형값의 sRGB 변환과 중앙값 3/255로 일치했다(`docs/ue5/HANDOFF.md` 좌석 렌더 비교). 이 경로에서 감마를 추가하면 색이 틀린다 |
| "`Noise`의 `Fast Gradient - 3D Texture`는 텍스처 샘플러 0" | **틀림** | 이 함수는 이름대로 3D 텍스처를 조회한다. 노이즈 비용은 실제 셰이더 통계로 확인한다 |
| "Translucent 블렌드면 Nanite가 꺼진다" | 맞음 | 그래서 반투명 메시 5개는 Nanite를 끄고 `M_S2C_Translucent`를 쓴다 |
| 표면별 PBR 수치 | 대부분 "추정" (원문 5절) | 사진 대조 전에는 시작값으로만 쓴다 |
| 셰이더 명령 수 84–128 | 추정 | 실제 값은 머티리얼 통계로 확인한다 |

## 표면별 시작값 (선형)

| 표면 | Base Color (선형) | Roughness (기본 / 범위) | Metallic | Specular | 모델 |
| --- | --- | --- | ---: | ---: | --- |
| 관중석 PP 좌석 (정점 컬러 × 틴트) | 틴트 (0.913, 0.913, 0.931) | 0.42 / 0.28–0.62 | 0 | 0.48 | Default Lit |
| 스탠드 콘크리트 / 통로 마모 | (0.342, 0.342, 0.323) / (0.223, 0.219, 0.205) | 0.85 / 0.70–0.92 | 0 | 0.45 | Default Lit |
| 지붕 막 / 케이블 | (0.731, 0.701, 0.631) / (0.072, 0.068, 0.063) | 0.68 / 케이블 0.45 | 0 / 0.85 | 0.50 | Subsurface, Opacity 0.72, SubsurfaceColor (0.831, 0.745, 0.565) |
| 필드 고무 시트 | (0.042, 0.045, 0.050) | 0.62 / 0.46–0.75 | 0 | 0.45 | Default Lit |
| 도장 펜스 | (0.144, 0.156, 0.171) | 0.58 / 0.38–0.68 | 0 | 0.50 | Default Lit |
| 스테인리스 난간 | (0.565, 0.578, 0.591) | 0.26 / 0.18–0.38 | 1 | 0.50 | Default Lit |
| LED 전광판 (꺼짐/켜짐) | (0.017, 0.018, 0.021) | 0.48 / 0.32–0.65 | 0.05 | 0.35 | Default Lit + Emissive 0–16 |
| 알루미늄 트러스 | (0.701, 0.723, 0.745) | 0.34 / 0.24–0.48 | 1 | 0.50 | Default Lit |
| 검은 무대 바닥 | (0.024, 0.025, 0.027) | 0.52 / 0.28–0.72 | 0 | 0.48 | Default Lit |
| 스피커 그릴 천 | (0.014, 0.014, 0.016) | 0.88 / 0.82–0.95 | 0 | 0.22 | Default Lit (+ Fresnel 미세 산란) |

## 제안 구조

- 마스터 3개: `MM_Dome_OpaquePBR`(대부분), `MM_Dome_RoofSubsurface`(지붕 막 + 45° 다이아몬드 케이블 격자를 월드 좌표로 생성, 케이블 간격 850cm), `MM_Dome_LEDDisplay`(픽셀 루버를 거리 25m 이내에서만, 밝기 파라미터로 꺼짐/켜짐).
- Static Switch: `bUseVertexColor`, `bUseMacroNoise`, `bUseUpwardWearAndDust`(`VertexNormalWS.Z` 기반 먼지·마모), `bUseProceduralGrid`(월드 좌표 줄눈, DDX/DDY 폭으로 원거리 감쇠).
- 좌석별 미세 변화: `WorldPosition / 55` → `Floor` → Cellnoise로 좌석마다 ±3% 명도·거칠기.
- Nanite 메시에서 절차형 노멀(DDX/DDY 범프)은 쓰지 말고 Roughness·Specular로 질감 표현.
- 전광판 Emissive는 8–16으로 억제하고, 간접광은 그림자 없는 RectLight 1개로 보충.
- 한 메시의 재질 슬롯 수를 줄여 Nanite shading bin을 줄인다.

## 원문의 추정 항목

좌석 6톤의 정확한 측색값과 마모 폭, 콘크리트 반사율·줄눈 간격, 필드 보호재의 제품 사양, 전광판 픽셀 피치(16mm 가정)와 개구율, 투어 무대 장비의 표면값, 셰이더 명령 수.
