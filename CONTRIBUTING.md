# Community contributions

Forks, fixes, portability work and further feature development are welcome. No personal credit is required for use of the original 0BSD project code; see LICENSE and THIRD_PARTY_NOTICES.md for dependency terms.

For a bug report, include:

- OS, CPU architecture, host/version, and MultiSamplomatic version.
- Reproduction steps, sample format and relevant slot/GUI/automation settings.
- Expected versus actual behaviour, and whether it reproduces in an otherwise empty project.
- Relevant build log or crash trace (remove personal paths/data and do not include copyrighted samples without permission).

For a proposed change, keep unrelated edits separate. Test project recall, kits, note release, looping, automation, output routing, undo/redo and relevant GUI interactions. See docs/RELEASE_SMOKE_TEST.md.

Changes to plug-in identity, parameter IDs/order or state serialization can break older projects. The existing CMake target, manufacturer code, plug-in code, bundle ID and communication folder are intentionally retained, also under the name MultiSamplomatic Live. If making a deliberately incompatible fork, document that decision and use a distinguishable identity to avoid host conflicts.

Community contributions are voluntary; there is no guaranteed support or release schedule.
