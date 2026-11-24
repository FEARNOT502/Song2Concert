# 도쿄 돔 공연 빔과 헤이즈

## 기준과 변경 내용

웹 앱의 섹션별 에이밍, 팬·틸트의 가속과 감속, 렌즈별 각도와 색, 4층 객석 빔을 UE 공연의 기준으로 삼았다. 레퍼런스에서 실루엣이 남는 무대와 객석, 조명 위치에 따라 다양한 폭으로 퍼지는 공기층, 렌즈에서 시작해 거리에 따라 약해지는 빛을 목표로 했다. [웹 큐](../../../src/three/show.js#L165) · [4층 라이트](../../../src/three/venues/dome-stand-lights.js#L25) · [도쿄 돔 공식 공연 영상 안내](https://shinee.jp/news/2024/0503_2207.html)

| 항목 | 구현과 근거 |
|---|---|
| 공연 큐 | 웹의 역할 11개, 장비 행, 비트에 따른 룩 교체, 프리코러스 조임, 브레이크 암전, 팬·틸트 속도를 현재 UE 곡 위치와 분석 섹션에 연결했다. 분석 없이 실행하면 120 BPM의 24마디 루프를 쓴다. [웹 역할과 패턴](../../../src/three/show.js#L19) · [웹 모터](../../../src/three/show.js#L165) · [UE 큐](../../../ue5/Source/Song2Concert/Private/Show/S2CWebRig.cpp#L82) · [UE 시계 샘플링](../../../ue5/Source/Song2Concert/Private/Show/S2CShowDirector.cpp#L398) |
| 빔 형태 | 반각을 Beam 0.025, Spot 0.100, Wash 0.220, PAR 0.200, 4층 0.025 rad로 유지했다. 렌즈 바인딩과 장비별 감쇠를 사용하며 근거리 바닥 Spot·Wash·PAR는 31.36 m로 제한한다. 넉넉하게 잡은 돔 경계와 프레임의 불투명 깊이로 나머지 빔을 제한한다. [웹 fixture](../../../src/three/rig.js#L218) · [웹 투사 거리](../../../src/three/rig.js#L310) · [웹 도쿄 돔 장비](../../../src/three/concert-production.js#L415) · [UE fixture](../../../ue5/scripts/create_dome_show.py#L35) · [UE 거리 제한](../../../ue5/Source/Song2Concert/Private/Show/S2CShowDirector.cpp#L587) |
| 투명한 산란 | 눈에서 보이는 빛의 경로가 광학 원뿔에 진입하고 나가는 지점을 구한다. 불투명한 표면 앞까지 남는 구간에서 두 지점을 샘플링해 반경, 길이, 거리 감쇠와 공기 농도를 반영한다. 끝은 서서히 사라지고 어두운 워시는 더 부드럽게 퍼진다. 닫힌 프록시의 안쪽 면으로 그려 진입 면이 화면 앞에서 잘려도 적분할 수 있다. 빔 색과 렌즈 발광을 분리했다. [웹 산란](../../../src/three/render.js#L62) · [UE 프록시](../../../ue5/scripts/create_dome_show.py#L92) · [UE 산란](../../../ue5/scripts/create_dome_show.py#L146) · [UE 렌즈](../../../ue5/scripts/create_dome_show.py#L305) |
| 환경 헤이즈 | 웹 라이트닝 패치의 돔 공기층, 하우스에 따른 농도와 커다란 결·고운 결을 참고했다. UE에서는 Exponential Height Fog에 무대 주변 Local Fog Volume 두 개를 더하고, 빔의 두 월드 공간 노이즈를 재생 장면 시간에 따라 흘린다. 볼류메트릭 실광은 제한된 서브셋에 적용한다. [웹 돔 공기](../../../src/three/rx/index.js#L42) · [웹 하우스 연동](../../../src/three/rx/index.js#L441) · [UE 환경](../../../ue5/scripts/create_dome_show.py#L573) · [UE 농도 제어](../../../ue5/Source/Song2Concert/Private/Show/S2CShowDirector.cpp#L640) |
| 장비 모델 | 31 Beam, 23 Spot, 21 Wash, 17 PAR, 18 객석용 빔으로 총 110개 광학 프록시를 사용한다. 7렌즈 워시는 발광점 7개와 광학 프록시 1개를 사용한다. 움직이는 요크와 헤드는 작은 인스턴스 뱅크로 구동하며 렌즈 중심에서 빔을 시작한다. [웹 헤드 피벗](../../../src/three/concert-models.js#L248) · [UE 바인딩](../../../ue5/Source/Song2Concert/Private/Show/S2CShowFixtures.cpp#L38) · [UE 자세](../../../ue5/Source/Song2Concert/Private/Show/S2CShowDirector.cpp#L579) |

## 캡처 방법

A25 6열 4번 카메라에서 핸드오프의 `-S2CPreview` 28, 0, 14, 38초를 적용했다. 각 구간을 4.25초 구동한 뒤 엔진 프레임을 저장하고, 구간의 2.5초 이후 GPU 시간을 모았다. 화면 초기화 속도와 윈도우 캡처 타이밍의 영향을 피하기 위해 원본 조명에 동일한 캡처 경로부터 추가했다. `baseline-*`가 변경 전, `optics-*`가 첫 중간 실험, `web-first-*`가 웹 큐를 적용한 밝기 시험, `final-*`가 빔·헤이즈 보정 결과다. 팬라이트까지 포함한 최종 파일은 `fanlights-*`다. 로그에는 `stat unit` 표시용 GPU 시간과 같은 구간에서 취한 원본 GPU 프레임 중앙값이 기록된다. [핸드오프](../CODEX-HANDOFF-BEAMS.md#L39) · [캡처 코드](../../../ue5/Source/Song2Concert/Private/Show/S2CShowDirector.cpp#L660)

| 시점 | 캡처 곡 위치 | 변경 전 관찰 |
|---|---:|---|
| Chorus | 32.250 s | 밝은 파란색과 주황색 원뿔이 겹쳐 하얗게 뭉쳤고 지붕과 무대 구조가 빛에 묻혔다. |
| Verse | 4.250 s | 마젠타 워시 면적과 포화가 커서 스크린과 무대 전면이 가려졌다. |
| Pre | 18.250 s | 보라색 팬과 반복된 원뿔 끝의 초승달 모양 단면이 드러났다. |
| Break | 42.250 s | 객석·지붕 경계 주변에 원뿔 끝으로 보이는 밝은 타원들이 남았다. |

| 시점 | 빔·헤이즈 보정 관찰 |
|---|---|
| Chorus | 보라색과 주황색이 공기 중에서 겹친다. 겹친 구간에도 지붕 패널과 트러스가 남는다. |
| Verse | 밝기가 무대 중심에 모이고 객석 위로는 낮은 농도의 보라색이 퍼진다. |
| Pre | 좁은 원뿔의 절단면이 보이던 위치를 넓고 부드러운 헤이즈가 채운다. 키와 워시가 만나는 무대 중앙은 네 시점 중 가장 밝게 남는다. |
| Break | 지붕 앞의 떠 있는 타원은 비교 시점에서 보이지 않는다. 낮은 밝기의 무대 다운라이트와 지붕 윤곽이 남는다. |

## GPU 시간

i7-8700과 RTX 2070 8 GB에서 1280×720 A25 게임 뷰포트로 측정했다. 단위는 ms이며 괄호는 원본 프레임 중앙값이다. 60 fps 프레임 예산은 16.67 ms다. 짧은 재생 구간에서 얻은 GPU 값으로 전체 공연의 프레임레이트를 판정할 수는 없다. [비교 기준](../CODEX-HANDOFF-BEAMS.md#L67) · [QHD 성능 제안](../render/QHD60_PROPOSAL_GPT62SOL.md)

| 시점 | 변경 전 | 초기 실험 | 빔·헤이즈 보정 | 표시값 증감 |
|---|---:|---:|---:|---:|
| Chorus | 14.752 (12.952) | 18.102 (17.877) | 12.631 (12.649) | −2.121 |
| Verse | 13.490 (11.858) | 16.279 (17.584) | 11.202 (11.193) | −2.288 |
| Pre | 13.784 (12.498) | 16.577 (17.584) | 13.958 (13.606) | +0.174 |
| Break | 10.987 (10.095) | 15.216 (14.297) | 10.053 (9.988) | −0.934 |

초기 실험은 Chorus +3.350 ms와 Break +4.229 ms를 기록했다. 두 키 SpotLight의 동적 그림자와 양면 투명 프록시의 오버드로우를 비용 후보로 봤다. 빔·헤이즈 보정에서는 그림자 없는 제한된 볼류메트릭 실광과 단면 프록시를 썼고 비교 시점에서 +3 ms를 넘는 구간은 사라졌다. 변경이 묶여 있어 개별 비용은 분리 계측하지 않았다. [최종 프록시](../../../ue5/scripts/create_dome_show.py#L92) · [실광 설정](../../../ue5/scripts/create_dome_show.py#L468)

## 팬라이트와 휴대폰 모드

웹 도쿄 돔 GENERAL의 팬라이트 포인트 45,679개에서 원본 위치, 층, 블록, 행, 방위각, 거리·높이 축, 밝기 시드와 크기를 내보냈다. 기존 통로 표지 1,082개는 팬라이트 모드 전환과 별개로 처리했다. Unreal에서 **L**을 누르면 응원봉과 휴대폰 모드를 바꾼다. 명령행의 \`-S2CFanPhones\`는 휴대폰 모드로 시작한다. [원본 속성](../../../src/three/people.js#L593) · [통로 표지](../../../src/three/concert-production.js#L723) · [내보내기](../../../ue5/scripts/export_dome_fanlights.py) · [제어](../../../ue5/Source/Song2Concert/Private/Show/S2CShowDirector.cpp#L295)

- 색과 효과는 웹 \`crowdLights\`의 11개 역할별 셰이더를 HLSL로 변환해서 사용한다. 2초 이징, 4·8마디 씬 변경, 20초 정체 시 전환, 프리코러스 2비트·1비트 체이스, 코러스 킥과 브리지 롤은 UE 쇼 시계에서 공급한다. [웹 운영 큐](../../../src/three/stage.js#L415) · [웹 장면 셰이더](../../../src/three/people.js#L701) · [UE 큐](../../../ue5/Source/Song2Concert/Private/Show/S2CShowDirector.cpp#L473)
- 화면에 보이는 응원봉과 휴대폰의 선택 기준은 웹의 시드 문턱값 0.93과 0.62다. 카메라를 향하는 쿼드에 웹 글로우의 반경별 투명도를 적용한다. 멀리 있는 응원봉은 최소 크기를 유지한다. 좌석별 색은 버텍스에서 계산하므로 수만 개 실광을 만들 필요가 없다. [웹 모드와 투영](../../../src/three/people.js#L856) · [웹 글로우](../../../src/three/core.js#L330) · [UE 재질](../../../ue5/scripts/create_dome_show.py#L343)

### 다시 생성하기

워크트리 루트에서 빌드된 로컬 웹 앱 \`dist\`와 기존 돔·관객 내보내기를 사용한다. \`python ue5/scripts/export_dome_fanlights.py\`를 실행한 뒤 기존 \`create_dome_show.py\` 커맨드렛을 실행한다. 새 좌석 데이터는 \`.ue5-local/export/crowd/fanlights.json\`에 들어가며, 쇼 생성이 끝나면 맵과 UE 에셋 자체에 포함된다. [내보내기](../../../ue5/scripts/export_dome_fanlights.py) · [쇼 생성](../../../ue5/scripts/create_dome_show.py#L484)

### 최종 측정

A25에서 720p 네 시점의 GPU 시간은 변경 전보다 3.65~6.32 ms 줄었다. 최종 1440p 네 시점은 모두 GPU 기준 16.67 ms 이내였다. 프리코러스는 16.02 ms로 여유가 가장 작다. 같은 카메라의 동일한 네 시점을 짧게 측정했다. [720p 로그](../../../.ue5-local/captures/codex-beams/capture-fanlights.log) · [1440p 로그](../../../.ue5-local/captures/codex-beams/capture-fanlights-qhd.log)

| 시점 | 720p 변경 전 | 720p 최종 | 1440p 빔·헤이즈 보정 | 1440p 최종 |
|---|---:|---:|---:|---:|
| Chorus | 14.752 | 8.754 (8.480) | 17.639 | 13.843 (13.636) |
| Verse | 13.490 | 7.174 (7.204) | 15.874 | 11.986 (11.916) |
| Pre | 13.784 | 10.132 (9.630) | 19.806 | 16.024 (15.484) |
| Break | 10.987 | 6.093 (6.143) | 14.138 | 10.000 (10.283) |

[720p 전후 비교](../../../.ue5-local/captures/codex-beams/comparison-720p.jpg) · [QHD Chorus](../../../.ue5-local/captures/codex-beams/fanlights-qhd-chorus.png) · [QHD Verse](../../../.ue5-local/captures/codex-beams/fanlights-qhd-verse.png) · [QHD Pre](../../../.ue5-local/captures/codex-beams/fanlights-qhd-pre.png) · [QHD Break](../../../.ue5-local/captures/codex-beams/fanlights-qhd-break.png)


### 화면 확인

코러스에서 객석 층마다 구역 색이 갈라지고, 벌스에는 좌우로 색이 천천히 바뀌는 패턴이 보였다. 프리코러스 캡처에서는 36.50비트에 체이스 스텝 3을 기록했다. 브레이크에는 빛이 낮은 주황색 계열로 잦아든다. 같은 브레이크에서 휴대폰 모드는 더 적은 수의 따뜻한 흰색 점으로 바뀌었다. 원본 시드에서 켜짐 조건을 충족한 수는 응원봉 42,489개와 휴대폰 28,508개다. 화면에 실제로 보이는 수에는 시야와 가림이 추가로 적용된다. [응원봉 로그](../../../.ue5-local/captures/codex-beams/capture-fanlights.log) · [휴대폰 로그](../../../.ue5-local/captures/codex-beams/capture-phones.log) · [응원봉 Break](../../../.ue5-local/captures/codex-beams/fanlights-break.png) · [휴대폰 Break](../../../.ue5-local/captures/codex-beams/phones-break.png)

## 빌드와 자동화

- UE 5.8.4 \`Song2ConcertEditor Win64 Development\` 빌드 성공. 조명 생성 커맨드렛의 맵 검사에서 오류와 경고가 각각 0건이었다. [빌드](../../../.ue5-local/captures/codex-beams/build-fanlights.log) · [커맨드렛](../../../.ue5-local/captures/codex-beams/regenerate-fanlights.log)
- \`Automation RunTests Song2Concert\` 선택 테스트 5개 통과. \`SongMapVectors\`, \`Decode\`, \`Equalizer1kHz\`, \`PlaybackClock\`, \`TrueStereoImpulse\`. 종료 코드 0. 화면은 별도 \`-game\` 캡처로 확인했다. [자동화 로그](../../../.ue5-local/captures/codex-beams/automation-song2concert.log)

## 남은 차이와 미확인 항목

- 기본 팔레트와 파일명 기반 룩으로 검증했다. 파일 재생 시 웹 음원 제목·아티스트와 앨범 아트가 제공하는 룩과 팔레트의 일치는 검증 범위 밖이었다. [웹 룩 시드](../../../src/three/stage.js#L472) · [UE 룩 선택](../../../ue5/Source/Song2Concert/Private/Show/S2CShowDirector.cpp#L160)
- 가림은 현재 뷰의 불투명 깊이와 돔 경계에 의존한다. 반투명 무대막, 빔 진행 방향의 그림자, 무대 영상의 실제 아트 입력, FOH 팬라이트 맵은 이 비교에서 검증하지 않았다. 근접 조명과 다른 좌석, 전체 공연의 1440p 프레임타임도 추가 확인이 필요하다. [UE 가림](../../../ue5/scripts/create_dome_show.py#L161) · [웹 FOH 맵](../../../src/three/foh-feeds.js#L25)
