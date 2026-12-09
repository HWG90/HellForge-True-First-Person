# Publication record: 0.7.3.1

- Published 2026-12-09. Asked for by the user ("and lets get a release out for the people", relayed by the feature
  session) and confirmed by the user in the release session before anything was published ("Yes, publish all").
- Source: main `d01bf86` (arm shadows, editor polish) plus the version commit `0754be8`, the tested-in-game line
  `1d5dfe9` and the notes fixes `cde50af` on branch `release/0.7.3.1`. Tag `v0.7.3.1` (annotated) on `cde50af`.
  The shoulder-aim turning hand fix (round 9) is not in it; it is planned for 0.7.3.2.
- Tests: all 103 `tests/run-*.sh` scripts pass at the release commit.
- DLL: built at the release branch with `bash build.sh --feel`, sha256
  `a2b1b4da65e50e7c295c6d0576ed823b16f1eedd78acfe8f77192774aed2903b`. Manifest version "0.7.3.1".
- ZIP: `True-First-Person-0.7.3.1-HellForge-25480438.zip`, 2058679 bytes, sha256
  `363b8b7d03d9993c86f7d2e38f451662c5ccd18002ef45428967301eb2d4b5b6`, 53 files: `true-first-person` (DLL, manifest,
  settings.json, LICENSE, NOTICE.md, README-TEST.md = docs/guides/TEST-BUILD-0.7.3.1.md), `overlay-host` (NEST
  0.8.3-tfp.5, goose_overlay.dll sha256 `3442e736…`, same as the installed copy) and `mcm` (DBF-MCM 0.1.74-hellforge.4,
  the same files as RC79's ZIP). One ZIP only; no TFP-Only archive.
- GitHub: pre-release https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.3.1, "True First Person
  0.7.3.1", notes from docs/releases/0.7.3.1-DRAFT.md with the Nexus link at the top.
- Nexus: https://www.nexusmods.com/helldivers2/mods/19283. The 0.7.0 main file was updated in place to "True First
  Person 0.7.3.1 (MCM and NEST included)", version 0.7.3.1, with the mod version updated to match; 0.7.0 archived.
  Description: a "New in 0.7.3.1" section, the poser's Edit: hand / Undo / Restore / Export / Import / Ctrl line,
  and the outdated "Animated arms" known issue removed.
- Playtest 1: renamed "Playtest 1: 0.7.3.1"; body updated (build link, ZIP name, NEST 0.8.3-tfp.5, the Animated arms
  known issue removed, the support hand checklist line); comment with the changes posted.
- Discord: the starter post in HellForge Official #mod-showcase is edited to 0.7.3.1 (new section, known issues,
  poser keys, links) and the post renamed "True First Person - Early Preview (0.7.3.1)".
