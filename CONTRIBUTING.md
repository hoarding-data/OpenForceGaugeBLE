# Contributing

Contributions are welcome after the owner opens the project for publication. Until then, coordinate before redistributing this release candidate.

Keep the protocol core independent of sensor drivers and Arduino where possible. Do not add blocking sensor/storage work to BLE callbacks, unbounded queues, fabricated metadata, hidden unit conversions, or features that are not exercised by tests. Preserve newtons internally and explicit little-endian serialization at the wire boundary.

Before submitting a change:

```sh
git diff --check
cmake -S . -B build/native -DOPENFORCEGAUGE_SANITIZE=ON
cmake --build build/native --parallel
ctest --test-dir build/native --output-on-failure
python3 -m unittest discover -s test/python -v
pio run
```

Hardware/app reports must identify firmware commit, binary checksum, board/module/load-cell details, safe test setup, OS/client versions, and raw evidence. Never submit credentials, private device identifiers, personal calibration, copied proprietary firmware/app code, or GPL-derived code under permissive project terms.

New source should carry the repository's approved SPDX identifier after the owner resolves the provisional license gate. Dependency additions require a license and redistribution review.
