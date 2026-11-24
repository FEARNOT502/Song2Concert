# 도쿄 돔 일반 모드 오디오 사양

Tokyo Dome `dome`의 `general` 레이아웃에서 사용자 FLAC/WAV를 재생하는 경로를 다룬다. 도쿄 돔은 일반 모드와 360 모드가 같은 `dome` 오디오 ID를 쓴다. 레이아웃에 따라 별도 오디오 ID를 선택하는 분기는 KSPO DOME에만 있다. `src/data.js:129–161`, `src/App.jsx:123–147`.

## 1. 파일 선택, 디코드, 재생

1. 파일 선택과 드래그 앤 드롭 모두 `File`을 큐에 넘긴다. `loadFront()`는 첫 항목을 `useEngine().loadFile()`에 넘긴다. 훅이 공유 `AudioEngine`을 준비하고 `engine.load()`를 호출한다. 실패하면 큐의 다음 파일로 넘어간다. 로드 성공 후 태그로 Live 자동 설정을 구하고 `setLive`, `setWetDry`, `setVolume`을 적용한 뒤 `play()`를 호출한다. `src/components/Modals.jsx:559–575,612–623`, `src/App.jsx:264–316`, `src/audio/useEngine.js:8–18,44–70`.
2. 실시간 `AudioContext`는 `latencyHint: 'playback'`으로 장치 기본 레이트에서 생성한다. `sampleRate > 48000`이면 48 kHz 컨텍스트를 다시 시도하며 생성 실패 시 원래 컨텍스트를 유지한다. 이 PC의 실시간 레이트는 실행 시 확인한다. 내보내기는 저장소 검증의 48 kHz를 기준으로 한다. IR은 항상 해당 컨텍스트의 레이트로 합성한다. `src/audio/engine.js:55–56,134–160,264–275,420`, `src/audio/impulse.js:505–509`, `scripts/verify-ir.mjs:18`.
3. `.flac`, `.wav`, `.aiff`, `.aif`는 버퍼 디코드가 우선이다. `File.arrayBuffer()` → `decodeAudioData()` → Float32 PCM `AudioBuffer` 순서이며, 브라우저가 해당 컨텍스트의 레이트로 리샘플한다. 디코더가 입력 버퍼를 분리할 수 있어 예외 시 파일을 다시 읽고 WASM FLAC 디코더를 시도한다. WASM 경로는 Worker를 우선 쓰며, 디코더가 돌려준 채널별 Float32 값을 원본 레이트의 `AudioBuffer`에 복사한다. 브라우저가 이 버퍼를 다른 레이트의 컨텍스트에서 재생할 때 레이트를 변환한다. `src/audio/engine.js:465–533,604–619,751–774`. [Web Audio API의 decodeAudioData](https://www.w3.org/TR/webaudio-1.0/#dom-baseaudiocontext-decodeaudiodata), [AudioBufferSourceNode 재생](https://www.w3.org/TR/webaudio-1.0/#playback-of-audiobuffer-contents).
4. 별도의 WASM WAV 디코더는 없다. 버퍼 디코드 실패 시 Blob URL을 `HTMLAudioElement`에 로드해 `MediaElementAudioSourceNode`로 연결하는 경로가 있고, 요소 로드가 실패하면 버퍼 디코드를 다시 시도한다. 파일 요소의 메타데이터 대기 한도는 15초다. 요소와 컨텍스트 레이트가 다르면 브라우저가 변환한다. 두 소스 모두 동일한 `graph.trim`에 들어간다. 다음 무손실 트랙 하나를 미리 디코드할 수 있고, 곡 전환 시 기존 컨볼버를 유지한다. `src/audio/engine.js:153–160,408–441,465–499,549–596,622–662,751–805`. [MediaElementAudioSourceNode](https://www.w3.org/TR/webaudio-1.0/#MediaElementAudioSourceNode).
5. 재생 DSP 내부에는 원본 16/24/32비트에 따른 분기가 없다. 재생과 별개인 앱의 **FLAC 내보내기**는 파일 앞 64 KiB에서 FLAC STREAMINFO 또는 WAV RIFF `fmt `의 레이트와 비트 깊이를 읽어 원본 레이트를 우선 복원하고, 해당 레이트의 스테레오 `OfflineAudioContext`에서 같은 그래프를 재사용한다. 레이트 정보가 없으면 기존 디코드 레이트 또는 44.1 kHz, 깊이 정보가 없으면 16비트다. `<=16`은 16비트, `>16`은 24비트 FLAC으로 양자화하며 인코더 압축 레벨은 5다. 모니터 볼륨은 unity, 도쿄 돔은 끝에 6초를 확보한다. `src/audio/bitdepth.js:10–45,80–101`, `src/audio/engine.js:889–945,965–973`, `src/audio/flac.js:43–61,76–98`, `src/App.jsx:476–491`.

## 2. 실시간 신호 그래프

아래에서 BP는 bandpass, HP/LP는 high/low-pass, LS/HS는 low/high-shelf, peak는 peaking이다. 스테레오 M/S는 `M=(L+R)/2`, `S=(L−R)/2`이고 `M+S`, `M−S`로 복원한다. LS/HS의 Q를 코드가 설정한 곳은 값을 기록했으며 Web Audio의 해당 필터 계수에는 Q가 사용되지 않는다. `src/audio/graph.js:536–582,672–696,732–741`. [BiquadFilterNode](https://www.w3.org/TR/webaudio-1.0/#BiquadFilterNode).

| 순서·분기 | 도쿄 돔에서 실행되는 처리 | 근거 |
|---|---|---|
| 입력 | `AudioBufferSourceNode` 또는 `MediaElementAudioSourceNode` → `trim` −9 dB → `subCut` HP 30 Hz/Q 0.7 → `in` → `air4k` HS 4 kHz/−0.759942 dB → `air10k` HS 10 kHz/−1.922206 dB → `direct`. 10 kHz 책정값 −2.682148 dB에서 첫 선반 값을 빼 두 번째 노드 게인을 구한다. | `src/audio/engine.js:408–441,751–756`, `src/audio/graph.js:45,70–76,237–245,392–422`, `src/audio/venuerooms.js:89–96,578–586` |
| 트랜지언트 병렬 | `air10k` → 3개 BP → 각 `transient` → 반환 게인 → `direct`에 가산. `(Hz, Q, amount, 반환 게인)`은 `(70, 1.2, 1.5, 1.0)`, `(220, 1.2, 1.3, 0.9)`, `(4200, 0.9, 1.35, 0.8)`. Worklet 미로드 시 생략. | `src/audio/graph.js:275–285,420–441` |
| 보컬 앵커 병렬 | `direct` → 스피커 규칙 모노 → BP 2600 Hz/Q 0.8 → `vocal-anchor` 입력 0. `direct` 스테레오 → LS 300 Hz/+7 dB → HS 5000 Hz/−6 dB → 입력 1. 모노 보정 성분을 unity로 `mixIn`에 합산. Worklet 미로드 시 생략. | `src/audio/graph.js:584–635` |
| dry/wet 공통 | `direct`와 앵커의 합인 `mixIn` → `mixOut`. 같은 `mixIn`의 모노 탭에서 BP 4000 Hz/Q 0.6, 게인 `10^(2.5/20)−1`의 보컬 밝기와 BP 1000 Hz/Q 0.35, 게인 `10^(voiceDb/20)−1`의 Live 보컬을 각각 `mixOut`에 가산한다. `voiceDb`는 Off 0, On +1.5다. | `src/audio/graph.js:307–315,371–377,451–484,823–827` |
| Dry | `mixOut` → M/S 분해 → S만 LS 700 Hz/−5.5 dB, 코드 Q 0.6 → M/S 복원 → `rigLow` LS 70 Hz/+1.6 dB, 코드 Q 0.7 → `dry` unity → `mix`. | `src/audio/binaural.js:145–149`, `src/audio/graph.js:536–582,724–730`, `src/audio/venuerooms.js:230–237` |
| Wet send | `mixOut` → M/S 분해 → M만 peak 1400 Hz/Q 0.7/−1.712293 dB → M/S 복원 → LS 160 Hz/−15.456171 dB → peak 320 Hz/Q 0.8/−1.593142 dB → HS 1439 Hz/−7.14 dB → 활성 컨볼버. `sendHF`는 생성 직후 2000 Hz이고 Dome 파라미터 적용 시 1439 Hz로 바뀐다. 반사 지연은 IR 안에 들어 있다. | `src/audio/graph.js:128–230,647–722,877–910`, `src/audio/impulse.js:195–218,395–429` |
| Wet return | 컨볼버 A/B는 모두 `normalize=false`. 정상 상태에서 활성 슬롯 게인 1, 유휴 슬롯 0. 두 슬롯 → `wet` → `mix`. 공간 전환 시 새 슬롯은 sin 곡선 0.25초, 이전 슬롯은 cos 곡선 1.20초로 교차하고 이전 슬롯은 약 1.25초에 해제한다. | `src/audio/graph.js:698–730,813–815,847–875,902–943`, `src/audio/engine.js:264–284` |
| 관중 병렬 | `in`에서 air EQ 전에 분기. S → HP 250 Hz → LP 8000 Hz, 각각 Q 0.707로 관중 오디오 입력을 만든다. S와 M에는 각각 BP 1500 Hz/Q 0.3을 적용해 검출기로 보낸다. `crowd-lift`의 스테레오 출력을 `mix`에 합산. Worklet 미로드 시 생략. | `src/audio/graph.js:317–323,486–534,724–730` |
| 합산·출력 | `mix` → LS 90 Hz/+11 dB, 코드 Q 0.5 → LS 45 Hz/+3 dB, 코드 Q 0.7 → Glue → `satIn` 1/6 → `sat` WaveShaper 4× 오버샘플 → `out` +1.08 dB → `volume` 기본 0.85 → Limiter → `AudioContext.destination`. `out`에서 FFT 1024 분석기로도 분기한다. | `src/audio/graph.js:45,61–68,252–264,724–797,890–893`, `src/audio/engine.js:71,162–164,430–439,734–738`, `src/App.jsx:77` |

Worklet과 비선형 처리의 재현 기준은 다음과 같다.

- **Transient.** 공통 검출기로 채널 간 최대 절댓값을 사용한다. 빠른 포락선 attack/release 0.8/30 ms, 느린 포락선 40/250 ms. `amount × max(fast/slow − 1, 0)`을 선형 `maxBoost=2`로 제한하고 2 ms 평활화한 다음 BP 출력에 곱한 증가분을 반환한다. 느린 포락선이 `1e−7` 이하면 목표 증가분은 0이다. `public/transient-processor.js:23–46,73–105`.
- **Vocal anchor.** 모노 보컬 대역과 스테레오 프로그램의 최대 절댓값 비율을 사용한다. 포락선 attack/release 100/800 ms, 장기 비율 15초, 보컬 피크 감쇠 8초, 시작 보정 8초, 보정 상승/하강 0.20/1.50초. 보컬 게이트는 추적 피크의 0.12, 프로그램 하한 `1e−5`, 선형 보정 상한 0.63. 게이트 아래에서는 직전 보정을 유지한다. `public/vocal-anchor-processor.js:39–79,105–145`.
- **Crowd lift.** S/M 포락선 검출 attack/release는 40/400 ms다. 관중 S/M 비율은 0.55–1.0 구간을 사용하고 관중 포락선은 상승 1.0초, 하강 0.3초, 반환 게인 glide는 0.25초다. FFT 1024/hop 256으로 넓은 S에서 음정 피크와 분산 성분을 분리한다. FFT 창 하나만큼 관중 분기에 지연이 생긴다(48 kHz에서 약 21.33 ms). 관중 포락선에 따라 분산부 보정(최대 1.23배)과 관중 반환의 2–7 kHz 감쇠(최대 −15 dB)를 완화한다. 좌/우 all-pass 지연은 `[1.7, 3.9, 6.1]`/`[2.3, 4.7, 7.3]` ms, 계수는 0.5이며 R 반환에는 극성을 반전한다. `public/crowd-lift-processor.js:25–32,65–135,188–220,244–355`.
- **Glue와 saturator.** Dome Glue amount 0.30 → threshold −13.8 dBFS, ratio 1.44:1, knee 12 dB, detector HP 120 Hz, attack/release 30/250 ms, makeup 약 +2.3833 dB (`(−6−threshold)×(1−1/ratio)`). Worklet 미로드 시 Glue를 건너뛴다. WaveShaper drive 0.25, 4097점 `tanh(0.25×s)/0.25` (`s`는 −6…6), drive 0.05 미만이면 선형 곡선. `src/data.js:135–137`, `src/audio/graph.js:252–264,745–773,890–893`, `public/glue-processor.js:25–54,117–163`.
- **Limiter.** Web Worklet은 160 Hz LR4 분할, 2 ms lookahead, 레이트에 따라 `len = max(8, round(0.002×rate))`, 밴드의 hold/attack 시정수 0.7/0.5×`len`, threshold −1.5 dBFS, release 0.12초다. 각 밴드의 게인 처리 후 재합산한 값이 threshold를 넘으면 soft knee를 적용한다. 대체 브라우저 컴프레서는 threshold −2 dBFS, knee 0, ratio 20:1, attack/release 2/150 ms다. `src/audio/graph.js:779–795`, `public/limiter-processor.js:29–30,79–116,133–146,185–246`.

### Dry/wet 기본값과 Live

Dry `gain=1.0`을 고정하고 Wet 게인만 조절한다. 기본 62는 UI의 기준점이다. `p=clamp(0,100,p)`라면 Wet return은 `max(−40, 3.5 + 10×log10((1+1.68²)/2) + liveWetDb + 0.24×(p−62))` dB이며 선형 변환은 `10^(dB/20)`이다. Off 기본 +6.313061 dB(×2.0685), On 기본 +4.913061 dB(×1.7606). Off 슬라이더 양끝은 −8.566939/+15.433061 dB로, 0에서도 잔향이 남는다. `engine.setBypass(true)`는 Wet을 0으로 보낸다. Wet/volume `setTargetAtTime`의 시정수는 20 ms다. `src/data.js:129–137`, `src/audio/venuerooms.js:126–138,174–181`, `src/audio/graph.js:574–582,994–998`, `src/audio/engine.js:701–738`.

Dome은 Live 적용 대상이다. 제목/파일명/앨범 태그의 정규식 결과를 `liveAuto`로 읽고 수동 `liveOverride ?? liveAuto`를 적용한다. On은 `liveWetDb` −1.4 dB, `mix` 전체 −1.5 dB, 1 kHz 보컬 중심 보정 +1.5 dB, Crowd `amount=4.5`; Off는 각각 0이며 `mix` 게인은 unity다. `mix`, 보컬, Crowd는 0.25초 선형 램프로 전환하고 Wet은 위 20 ms 규칙을 쓴다. 두 모드가 같은 IR을 사용한다. `src/audio/live.js:12–46`, `src/App.jsx:123–148,286–312`, `src/audio/graph.js:371–377,813–836,994–998`, `src/audio/engine.js:718–730`.

## 3. 도쿄 돔 IR과 청취 위치

### 합성 입력

`synthesizeIR({venueId:'dome', sampleRate, seed:venueSeed('dome')})`에서 seed는 문자 코드 합에 1을 더한 **422**다. 런타임 Worker는 같은 순수 합성 함수를 캐시를 건너뛰어 호출하고 네 채널을 전송한다. Worker가 없거나 실패하면 메인 스레드 합성으로 돌아간다. 결과는 컨텍스트 레이트의 4채널 `AudioBuffer`로 복사된다. `src/audio/engine.js:264–275,416–420`, `src/audio/impulse.js:349–368,505–512`, `src/audio/impulse.worker.js:14–22`, `src/audio/impulseworker.js:41–57,67–85`.

| 입력 | Dome 모델 | 근거 |
|---|---|---|
| 방 | 음향 좌표는 X 폭, Y 깊이, Z 높이(m). 경계 `178×178×50`, RT 계산 체적 `1,240,000 m³`. x0/x1/y1/z0 `audience`, y0 `arenaTreated`, z1 `domeMembrane`. | `src/audio/venuerooms.js:1–24,363–367`, `src/audio/roomacoustics.js:117–133` |
| 유효 흡음 면적 | `audience` 25,000 m², `domeMembrane` 35,000 m², `turf` 13,000 m², `concrete` 8,000 m². 대역별 재료 흡음·산란 및 공기 흡음을 모델에서 적용한다. | `src/audio/venuerooms.js:368–373`, `src/audio/roomacoustics.js:26–103,117–133` |
| 무대·PA | 무대 `(89,15,11)`, 반폭 14 m, 메인 L `(75,15,11)`·R `(103,15,11)`, angle directivity 0.88, diffuse ratio Q=5, `RIG_POWER=2.4`. | `src/audio/venuerooms.js:30–46,69–76,209–216,374,423–435` |
| 딜레이 필 | L `(55,63,9)`, 0.31/11 ms, R `(126,77,9)`, 0.31/16 ms, L `(47,106,12)`, 0.21/27 ms, R `(134,95,12)`, 0.21/34 ms. 레벨과 전기적 지연 설정이며, 반사 합성에서 비행시간 차이와 도착 각도를 계산한다. | `src/audio/venuerooms.js:501–506,529–573` |
| 청취점 | `listenerPosition`은 음향 모델 FOH `(92,70,1.6)`을 반환한다. 무대 중심 거리 `55.87808157 m`를 직접음 air EQ와 통계 잔향에 사용한다. A25 6열 4번의 웹 좌석 `(-0.02,2.003,138.06) m`와 보행 위치는 장면으로 전달되며 합성 입력에는 들어가지 않는다. | `src/audio/venuerooms.js:374–375,578–586`, `src/audio/graph.js:240–245`, `src/audio/impulse.js:370–402,435–439`, `src/App.jsx:142–147,244–254,645–659`, `docs/ue5/HANDOFF.md:74,96` |

### 네 경로, 길이, 레벨

- 메인 L과 R 각각의 초기 반사를 좌·우 귀에 렌더링한다. 순서는 `ch0 L→L`, `ch1 L→R`, `ch2 R→L`, `ch3 R→R`이다. 초기장은 이미지 소스 최대 4차, 도쿄 돔 `tMix=150 ms`까지의 반사와 유효 fill을 쓴다. `tMix+20 ms=170 ms` 버퍼의 마지막 25%에 half-cos taper를 적용한다. 첫 경계 반사 지표 `gap=84.145 ms`와 분산음 시작 시각은 따로 계산한다. 분산음은 첫 반환부터 시작하며 Dome 상승 시간은 30 ms다. `src/audio/impulse.js:370–429,440–459`, `src/audio/roomacoustics.js:330–399`, `docs/ue5/audio/export-dome-ir.mjs:9–12,106–129`.
- 반사 렌더의 binaural 값은 가상 머리 반경 0.0875 m, 음속 343 m/s, Woodworth ITD(옆쪽 약 0.656 ms), 먼 귀에 소수 샘플 지연, Brown–Duda 1-pole 머리 음영 필터다. 음영은 `θmin=150°`, `alpha` 하한 0.1을 사용한다. 초기 경로마다 입사각이 다르다. 직접음에는 Dry 절의 M/S 저역 크로스피드가 있고, 카메라 회전이나 머리 추적 정보가 IR에 전달되지 않는다. `src/audio/binaural.js:21–50,57–98,145–149`, `src/audio/impulse.js:195–218,370–409`, `src/audio/graph.js:536–582`, `src/App.jsx:142–147,244–254`.
- 모델 옥타브 RT60은 `125/250/500/1000/2000/4000/8000 Hz` 순으로 `6.2571/4.6322/3.7907/3.4692/3.0127/2.2709/1.2072 s`. 가장 긴 RT에 `×1.05+0.05`를 적용하고 5초로 제한하므로 **48 kHz에서 채널당 240,000 프레임, 5.00초**다. 각 채널의 후기장 난수열은 `seed*2654435761 + c*40503 + 7`로 분리한다. `targetRev=0.18321399`, 네 후기장 에너지의 합을 `targetRev×2×2.4`로 맞춘 후 초기장에 더하고 마지막 8%(0.40초)를 half-cos로 감쇠한다. 출력에 피크 정규화를 적용하지 않으며 Web Audio 컨볼버도 `normalize=false`다. `src/audio/roomacoustics.js:26–32,117–133,384–399`, `src/audio/impulse.js:374–385,435–500`, `src/audio/graph.js:698–722`, `docs/ue5/audio/export-dome-ir.mjs:100–129`.
- `*`가 컨볼루션일 때 **`Y_L = X_L * ch0 + X_R * ch2`**, **`Y_R = X_L * ch1 + X_R * ch3`**다. `X`는 Wet send EQ를 거친 스테레오다. 귀별 합에 별도 0.5를 곱하지 않는다. 네 채널 파일은 true-stereo 행렬용이며 채널 번호가 경로를 정의한다. Wet return 게인은 이 합 뒤에서 한 번만 적용한다. `src/audio/impulse.js:395–429,505–509`, `src/audio/graph.js:698–730`, `scripts/smoke/index.html:114–145`. [Web Audio ConvolverNode](https://www.w3.org/TR/webaudio-1.0/#ConvolverNode).

### 내보내기 및 측정

`node docs/ue5/audio/export-dome-ir.mjs`는 `scripts/verify-ir.mjs`와 같은 48 kHz로 원본 IR을 합성한다. `.ue5-local/export/ir/`에 4채널 little-endian IEEE Float32 WAV를 프레임 단위 인터리브로 쓰고, 같은 값의 모노 WAV 4개와 JSON을 생성한다. 멀티채널은 `WAVE_FORMAT_EXTENSIBLE`에 IEEE Float와 mask 0을 선언해 스피커 배치 없이 순서를 보존한다. 모노 파일은 `WAVE_FORMAT_IEEE_FLOAT`를 쓴다. FIR 자산의 샘플레이트와 UE 재생 레이트가 같아야 이 파일을 샘플 단위 비교에 쓸 수 있다. `scripts/verify-ir.mjs:18,67–71`, `docs/ue5/audio/export-dome-ir.mjs:9–12,30–62,100–162`. [WAVEFORMATEXTENSIBLE](https://learn.microsoft.com/en-us/windows/win32/api/mmreg/ns-mmreg-waveformatextensible), [DIRECTOUT 채널 배치](https://learn.microsoft.com/en-us/windows-hardware/drivers/audio/dsspeaker-directout-speaker-configuration).

RT60은 중앙 소스를 양쪽 입력에 같은 레벨로 넣어 귀별로 `ch0+ch2`와 `ch1+ch3`를 만들고 `gap+tMix` 이후 T20 회귀 결과를 귀별 평균한다. ‘중역’은 500 Hz와 1 kHz 평균이다. EDT는 wet만 사용한다. C80은 각 귀의 dry unity 임펄스 에너지를 더하고, 옥타브별 C80에는 같은 대역 필터를 거친 unity 임펄스 에너지를 더한다. 이 지표에는 그래프의 send EQ·Wet return·리미터를 적용하지 않는다. 내보내기와 저장소 검증에서 **모델 RT60 3.63 s, 측정 RT60 3.72 s, C80 +7.10 dB**가 일치했다. 내보내기의 광대역 EDT는 **1.93 s**다. JSON에 7개 옥타브의 모델/측정 RT60·EDT·C80과 채널별 peak/RMS를 저장한다. `scripts/verify-ir.mjs:67–113`, `src/audio/iranalysis.js:41–85,146–170`, `docs/ue5/audio/export-dome-ir.mjs:64–98,130–144,155–158`, `.ue5-local/export/ir/tokyo-dome-general.json`의 `analysis` 항목.

## 4. 조명에 전달하는 재생 시간

버퍼 재생에서 `engine.currentTime`은 `(ctx.currentTime − _bufStartedAt) + _bufOffset`을 트랙 길이로 제한한다. 일시정지 시 `_bufOffset`, 요소 경로에서는 `element.currentTime`을 돌려준다. 시크는 위치를 갱신하고 재생 중이면 새 버퍼 소스를 그 오프셋부터 시작한다. `src/audio/engine.js:751–774,808–858`.

`App.jsx`의 `getClock` 콜백이 매 호출에서 `engine.currentTime`을 읽어 `Scene`의 `clock` prop으로 전달한다. `Scene`이 `stage.setSongMap(songMap, clock)`을 호출해 `songClock`을 등록하고, 매 프레임 `beat.update(..., { map, time })`가 곡의 절대 재생 초를 받는다. `songMapFor(f)`는 음원 전체를 비동기로 분석한다. 맵이 준비되기 전에는 `getAnalyser`로 받은 `graph.out`(볼륨/리미터 전)의 FFT로 킥을 감지한다. 조명 콜백에는 출력 장치나 리미터 지연의 보정값을 더하지 않는다. `src/App.jsx:115–122,307–316,620–628,645–659`, `src/components/Scene.jsx:132–143`, `src/three/stage.js:334,561–564`, `src/three/beat.js:68–106,125–159`, `src/audio/engine.js:430–439`.

## UE로 옮길 수치

| 항목 | 구현 기준 | 근거 |
|---|---|---|
| PCM 및 레이트 | Float32 PCM. 검증 48,000 Hz. 브라우저는 장치 기본 레이트에서 시작하며 48,000 Hz 초과 시 48,000 Hz로 재생성을 시도. | `src/audio/engine.js:55–56,134–160,504–533,604–619`, `scripts/verify-ir.mjs:18` |
| IR | `dome`, seed **422**, 48 kHz에서 **5.00 s / 240,000 frames**. `ch0 L→L`, `ch1 L→R`, `ch2 R→L`, `ch3 R→R`. 자동 정규화 끔. | `src/audio/impulse.js:370–429,480–512`, `src/audio/graph.js:698–722` |
| FOH 및 IR 시간 | `[92,70,1.6] m`, 무대 중심 거리 `55.8781 m`. 초기 반사 최대 4차, `tMix=150 ms`, 경계 반사 지표 `84.145 ms`, 후기장 상승 `30 ms`, 끝 taper `400 ms`. | `src/audio/venuerooms.js:363–375,578–586`, `src/audio/impulse.js:379–428,435–490` |
| IR 측정 기준 | 중역 모델 RT60 **3.63 s**, 측정 **3.72 s**. 광대역 EDT **1.93 s**, C80 **+7.10 dB**. | `scripts/verify-ir.mjs:67–113`, `docs/ue5/audio/export-dome-ir.mjs:64–98,155–158` |
| 입력/공기 EQ | −9 dB → HP 30 Hz/Q 0.7 → HS 4 kHz/−0.759942 dB → HS 10 kHz/−1.922206 dB. | `src/audio/graph.js:45,70–76,237–245,392–422`, `src/audio/venuerooms.js:89–96` |
| 트랜지언트 | `(Hz, Q, amount, return)` = `(70,1.2,1.5,1)`, `(220,1.2,1.3,0.9)`, `(4200,0.9,1.35,0.8)` 병렬 가산. 선형 boost cap 2, 검출 attack/release 0.8/30 ms와 40/250 ms, gain smoothing 2 ms. | `src/audio/graph.js:275–285,420–441`, `public/transient-processor.js:23–46,73–105` |
| 센터 보컬 | Anchor BP 2600 Hz/Q 0.8, 참조 LS 300 Hz/+7 dB와 HS 5 kHz/−6 dB, 보정 상한 0.63. Bright BP 4 kHz/Q 0.6/`10^(2.5/20)−1`. Live BP 1 kHz/Q 0.35/`10^(1.5/20)−1`. | `src/audio/graph.js:307–315,451–484,584–635,823–827`, `public/vocal-anchor-processor.js:39–79` |
| Dry | M/S의 S만 LS 700 Hz/−5.5 dB → 복원 → LS 70 Hz/+1.6 dB → unity. | `src/audio/graph.js:536–582`, `src/audio/binaural.js:145–149`, `src/audio/venuerooms.js:230–237` |
| Wet EQ | M만 peak 1400 Hz/Q 0.7/−1.712293 dB → 복원 → LS 160 Hz/−15.456171 dB → peak 320 Hz/Q 0.8/−1.593142 dB → HS 1439 Hz/−7.14 dB → 컨볼루션. | `src/audio/graph.js:128–230,647–722,877–889` |
| Wet 레벨 | 기본 62. Off `+6.313061 + 0.24×(p−62)` dB, On은 추가 −1.4 dB. Dry 고정, Wet과 볼륨 시정수 20 ms. 공간 교체 시 Wet 슬롯 0.25 s in / 1.20 s out. | `src/audio/graph.js:813–815,902–943,994–998`, `src/audio/venuerooms.js:126–138,174–181`, `src/audio/engine.js:701–738`, `src/data.js:129–137` |
| Live 추가값 | `mix` −1.5 dB, 보컬 +1.5 dB, Crowd amount 4.5. 변경 램프 0.25 s. Crowd 오디오 HP/LP 250/8000 Hz Q 0.707, 검출 BP 1500 Hz/Q 0.3, FFT/hop 1024/256. | `src/audio/graph.js:317–323,371–377,486–534,813–836`, `public/crowd-lift-processor.js:65–87` |
| 합산 버스·출력 | LS 90 Hz/+11 dB → LS 45 Hz/+3 dB → Glue 0.30(−13.8 dBFS, 1.44:1, knee 12 dB, HP 120 Hz, 30/250 ms) → tanh drive 0.25, 4× → makeup +1.08 dB → volume 0.85. | `src/audio/graph.js:61–68,252–264,724–797,890–893`, `src/data.js:135–137`, `src/App.jsx:77`, `public/glue-processor.js:25–54,117–155` |
| 리미터·조명 탭 | −1.5 dBFS, 2 ms lookahead, LR4 160 Hz, release 120 ms. Analyser FFT 1024는 volume 전. 조명 시각은 렌더 프레임마다 재생 위치(초). | `src/audio/graph.js:771–795`, `public/limiter-processor.js:29–30,79–116,133–146`, `src/audio/engine.js:162–164,430–439,844–858`, `src/App.jsx:117–122`, `src/three/stage.js:334` |

## 5. 검증 범위

- Node 검증은 합성기와 IR의 신호·파일 포맷을 다룬다. 실제 브라우저에서 이 PC의 `AudioContext.sampleRate`, 사용자 FLAC/WAV의 디코더 분기, 음성 비교, 끝단 지연은 이번에 측정하지 않았다. 앱이 컨텍스트를 만든 뒤 `sampleRate`를 읽고 같은 파일과 레이트로 두 플랫폼의 출력과 조명 시계를 비교할 수 있다. `src/audio/engine.js:134–160,465–533,844–858`, `src/App.jsx:117–122`, `docs/ue5/audio/export-dome-ir.mjs:9–12`.
- UE의 WAV 임포트, 채널 순서, 필터와 출력의 수치 일치 여부는 미검증이다. 네 모노 파일을 `L→L`, `L→R`, `R→L`, `R→R` 슬롯에 고정하고, L만/R만의 unity 임펄스를 각각 입력해 출력 두 채널을 원본 경로와 비교하는 것이 첫 확인이다. `src/audio/impulse.js:395–429,505–509`, `scripts/smoke/index.html:114–145`, `docs/ue5/audio/export-dome-ir.mjs:9–12,149–153`.
