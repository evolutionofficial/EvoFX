# EvoFX
Modul efek untuk EvoStudio (C++17, header-only, tanpa JUCE). Semua ditulis sendiri, tidak menyalin kode GPL.

Isi: `Delay` (tempo sync, width, modulation, ducking), `ParametricEq` (8 band, slope 12-48 dB/oct), `Analyzer` (spektrum), `Compressor` (transparan).

Pakai: `prepare(sampleRate)` sekali, lalu `process(channels, numChannels, numSamples)`. Maksimal stereo.
`setParams` / `setBand` dipanggil dari thread audio (atau sebelum audio jalan).

Tes: `cmake -B build && cmake --build build && ctest --test-dir build -C Debug`

Belum: tampilan, pemasangan ke EvoStudio, uji dengar, build Windows/Mac.
