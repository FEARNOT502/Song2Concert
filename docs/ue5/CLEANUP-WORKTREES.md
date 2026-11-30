# 통합이 끝난 워크트리 폴더 지우기 (2026-11-30)

아래 8개 워크트리는 브랜치가 모두 `claude/ue5-integrate`에 들어가 있다. 패키지와 빌드 중간물은 이미 지웠고, 남은 것은 소스·콘텐츠 체크아웃이다(워크트리마다 수 GB).

브랜치(커밋)는 남으니 작업 내용은 사라지지 않는다. 다만 폴더 안의 캡처·로그 같은 커밋하지 않은 파일은 함께 지워진다.

`ue5-first-session`에는 테스트 음원(`.ue5-local/test-audio`)이 있었는데, `ue5-integrate`에도 복사해 두었다. Antigravity 지시서가 옛 경로를 가리키니, Antigravity 작업이 끝난 뒤에 지운다.

PowerShell에서 저장소 폴더(`C:\Users\ljwoo\Downloads\Song2Concert`)로 이동한 뒤 실행한다.

```powershell
cd C:\Users\ljwoo\Downloads\Song2Concert
git worktree remove --force .worktrees\kspo-concourse-connection
git worktree remove --force .worktrees\ue5-kspo
git worktree remove --force .worktrees\ue5-venues-codex
git worktree remove --force .worktrees\ue5-venues-ag
git worktree remove --force .worktrees\ue5-stage2-codex
git worktree remove --force .worktrees\ue5-visuals
git worktree remove --force .worktrees\ue5-stage3-codex
# Antigravity 3단계가 끝난 뒤:
git worktree remove --force .worktrees\ue5-first-session
git worktree prune
```

남기는 것:
- `ue5-integrate`: 지금 기준 브랜치
- `ue5-stage3-ag`: Antigravity 작업 중
- 저장소 루트(main)
