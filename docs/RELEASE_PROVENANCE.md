# Release provenance

## MultiSamplomatic Live

Each release has a tag in this repository. The ready-made build is compiled from that tag with Visual Studio 2022 and unmodified JUCE 8.0.6 (commit `51a8a6d7aeae7326956d747737ccf1575e61e209`). The source of the plug-in (the archives GitHub adds to a release) and the source of JUCE are attached to the same release.

## Original V5.1.0

Alpha 8 source ZIP SHA-256: `273b113b0044931a5cfbb1e2d8b7e7b4158408cdd4d9711cfa9c348708063c06`. All four C++ files, three Lua scripts and CMakeLists.txt match byte-for-byte. See BASELINE_SHA256.txt.

Identity retained: MultiSamplomatic V5, Subject Audio, OAtl, Msv6, com.openaudiotools.multisamplomatic.v4alpha3. CMake version was already 5.1.0. Alpha 8 testing passed (44 checks, user-reported) and beta use was accepted by the user. Final package compilation and smoke test pending.
