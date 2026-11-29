# Publication record: 0.7.0 (first Nexus preview)

- Published 2026-11-29. Asked for by the user in the feature session ("Make a release of this build so far though.
  Despite things not working 100%"; "Make a nexus release page too at this point. Remove the \"Feel\" from the name and
  just change it to a version number."; "Rename it once its on the nexus page"; "rename the github pre-release too
  after release"). Confirmed by the user in the release session before anything was published ("Publish all"), with
  one three-mod ZIP to extract and Nexus through Claude in Chrome. HellForge 0.5 still takes one mod per ZIP ("A zip
  holds one mod ... unpack it and add each mod's folder or zip on its own"), so the ZIP can't be imported whole.
- Source: `63f6de8` "0.7.0: first Nexus preview". Tag `v0.7.0` (annotated) on `0979b6a`, which is `63f6de8` plus
  `docs/guides/TEST-BUILD.md` for 0.7.0. origin/main had moved on (rounds 67-71, not in 0.7.0), so the notes commit
  went into main by a merge (`44ca461`).
- DLL: rebuilt at `63f6de8` in the repository's own checkout by the feature session, sha256
  `bdf332e824804c399be8eaa08bb4c09427e549dc3321762a89b3375ebbbf040e`. The tested build `01d3be4d…` was overwritten in
  dist/ before the release and could not be reproduced byte for byte; same commit, which passed 92/92 scripts, the
  harness tests and the build. Manifest version "0.7.0" (identical to `manifests/feel/hellforge-mod.json` at the
  tag).
- Asset: `True-First-Person-0.7.0-HellForge-25480438.zip`, sha256
  `5f937d242414a05bfef079b4ec456059ee8c528fa063ebb0ee9513ab921bd1b7`, 54 files: true-first-person (the DLL, manifest,
  settings, README-TEST.md = TEST-BUILD.md at the tag, LICENSE and NOTICE), plus NEST 0.8.3-tfp.1 and DBF-MCM
  0.1.74-hellforge.4 as in feel.59. No personal details in any packaged file. Downloaded back from GitHub and
  matching.
- GitHub: pre-release https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.0. Created as "True First
  Person 0.7.0 (early preview, HellForge 25480438)", then renamed "True First Person 0.7.0" once Nexus was live, with
  the Nexus link at the top of the notes.
- Nexus: new page https://www.nexusmods.com/helldivers2/mods/19283, "(HELLFORGE) True First Person - Early Preview",
  version 0.7.0, category User Interface (as DBF Reforged 17564). Tags: AI-Generated Content, AI Media, Quality of
  Life, Gameplay. AI disclosure: AI-Generated (code) and AI-Generated (page text). Main image: the user's in-game
  screenshot (converted from WebP to JPEG). Main file "True First Person 0.7.0 (MCM and NEST included)" = the same
  ZIP. The description covers: HellForge only and early preview at the top, install (extract), First Person Controller
  off, buttons, the poser, limitations and known issues (Animated arms has no visible effect yet), and where to report.
- Playtest 1: renamed "Playtest 1: 0.7.0", body updated (build link, ZIP name, known issues), comment posted.
- Discord: the post in HellForge Official #mod-showcase is edited to 0.7.0 with the Nexus and GitHub links, and
  renamed "True First Person - Early Preview (0.7.0)" after the Nexus page went live.

## Correction, 2026-11-29

The install steps named private mods (First Person Controller, First Person + VR Mode, the rig trial). They now read "Switch off any other first-person mod. Two cannot run together." on the Nexus description, the GitHub release notes, the Playtest 1 body and TEST-BUILD.md (f9d0919). The Discord post never named them.
The same line was fixed in the notes of every older pre-release that had it (feel.18, 19, 50, 51, 52, 56, 59). Afterwards no release notes and no issue or comment names those mods.
