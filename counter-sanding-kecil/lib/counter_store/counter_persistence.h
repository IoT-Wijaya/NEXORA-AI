#pragma once
#include <stdint.h>
#include "counter_store.h"
#include "iblob_store.h"

enum class CounterLoadResult : uint8_t
{
    Loaded,   // nilai tersimpan dipulihkan
    NotFound, // belum pernah disimpan (boot pertama); counter tetap 0
    Corrupt   // ada data tetapi rusak; counter tetap 0, data ditimpa saat simpan berikutnya
};

enum class CounterSaveResult : uint8_t
{
    Nothing, // tidak ada yang perlu disimpan, atau belum waktunya
    Saved,
    Failed // gagal menulis atau pembacaan ulang berbeda; dicoba lagi sesudah selang berikutnya
};

const char *counterLoadResultCode(CounterLoadResult result);

// Menyimpan counter ke flash agar restart (termasuk update OTA) tidak menghapus hitungan.
//
// SEMUA metode dipanggil dari SATU task saja (setup() sebelum task dibuat, lalu networkTask),
// karena penyimpanan NVS di bawahnya tidak dijamin aman dipakai dua task.
// Pola pemakaian di networkTask:
//     if (counters.takeDirty()) { ...publish...; persistence.noteChanged(); }
//     persistence.service(millis());
// Penulisan dibatasi satu kali per selang agar flash tidak cepat aus.
class CounterPersistence
{
public:
    CounterPersistence(IBlobStore &blobs, CounterStore &counters, const char *key, uint32_t minIntervalMs);

    // Sekali di setup(), SEBELUM task dibuat. Tidak menandai perubahan.
    CounterLoadResult load();

    // Ada perubahan yang belum tersimpan.
    void noteChanged() { pending_ = true; }

    CounterSaveResult service(uint32_t nowMs);

    // Simpan SEKARANG bila ada yang tertunda (tanpa menunggu selang). Dipakai tepat sebelum
    // restart terkendali. true bila tidak ada yang tertunda atau penyimpanan berhasil.
    bool flush();

    bool pending() const { return pending_; }

private:
    bool tulisSekarang();

    IBlobStore &blobs_;
    CounterStore &counters_;
    const char *key_;
    const uint32_t minIntervalMs_;
    bool pending_;
    bool pernahMencoba_;
    uint32_t percobaanTerakhirMs_;
};