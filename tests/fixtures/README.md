# v0.1 compatibility fixture

`v0.1-state.xml` was produced by the actual V0.1 processor binary
(`DumpV1State` linked against the V0.1 `shooter_core` snapshot) on 2026-11-20.
It contains one stereo-capable path in **Transient**, empty Kick/Mech lanes, a
missing path in **Tail**, `repeatRate=12.5` and `holdRepeat=0`.

The test suite embeds the same XML so it is self-contained. At run time the
`/__SHOOTER_V1_FIXTURE__` path token is replaced with the temporary fixture
directory. Nothing else is rewritten.
