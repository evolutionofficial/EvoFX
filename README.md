# EvoFX
Efek untuk EvoStudio (C++17, header-only, tanpa JUCE di mesinnya). DSP ditulis sendiri.

22 efek terdaftar di `include/evofx/Registry.h`, plus meter `Loudness` (LUFS) dan `Analyzer` (spektrum).

## Pakai di EvoStudio
`auto fx = evofx::registry()[i].create(); fx->prepare(sr); fx->set(param, nilai); fx->process(ch, 2, n);`
Laporkan `fx->latency()` ke mixer untuk kompensasi delay. Delay sync: `fx->setTempo(bpm)`.

## Tes
`cmake -B build && cmake --build build --config Release && ctest --test-dir build -C Release`

## Plugin VST3 / AU
`cmake -B build -DEVOFX_PLUGINS=ON` (mengunduh JUCE 8, lisensi JUCE berlaku untuk bagian plugin).
GitHub Actions membangunnya untuk Windows dan macOS: tab Actions, unduh artifact.

## Status
- Tampilan masih editor standar, belum desain EvoStudio.
- Karakter FET/Opto adalah model perilaku, belum dicocokkan dengan alat asli.
- Belum ada uji dengar.
