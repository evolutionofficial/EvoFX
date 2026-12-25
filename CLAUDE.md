# EvoFX - catatan untuk Claude Code
Bahasa: Indonesia santai (aku-kamu). Panggil pemilik "Jeffry" atau "bro".

## Proyek
Efek bawaan EvoStudio (DAW Jeffry, JUCE/C++, D:\EvoStudio). Proyek EvoFX terpisah: jangan ubah
EvoStudio kecuali diminta; persiapan show tahun barunya diutamakan.
Baca README.md (cara build) dan docs/TARGET.md (patokan mutu per efek; prioritas: kualitas audio).

## Keadaan (26 Des 2026)
- 22 efek + meter LUFS, tes lolos, CI Windows dan macOS lolos. Belum ada uji dengar.
- Plugin masih editor standar JUCE. Desain UI ada di Jeffry (EvoStudio_Design_Assets_2.zip),
  belum masuk repo. Logo Evolution harus pakai file asli, jangan digambar ulang.
- Knob "MOD" di desain Delay belum jelas fungsinya: tanyakan.
- Desain EQ ada dua (terang "EvoStudio EQ" dan silver "Evo Audio"): belum dipilih.

## Aturan kerja
- DSP ditulis sendiri; jangan salin kode GPL.
- Perubahan lewat branch + PR. Model utama mengaudit, menulis kartu tugas, subagent Haiku
  mengeksekusi, model utama memverifikasi.
- Sebelum PR: cmake -B build && cmake --build build --config Release && ctest --test-dir build -C Release
