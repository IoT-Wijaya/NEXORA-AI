#include <unity.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>
#include "counter_codec.h"
#include "counter_persistence.h"

namespace
{
    struct FakeLock : ILock
    {
        void lock() override {}
        void unlock() override {}
    };

    struct FakeBlobs : IBlobStore
    {
        std::map<std::string, std::vector<uint8_t>> isi;
        bool gagalTulis = false;
        bool rusakkanSaatTulis = false; // menyimpan byte yang berbeda dari yang diminta
        int jumlahTulis = 0;

        int read(const char *key, uint8_t *buffer, size_t capacity) override
        {
            auto it = isi.find(key);
            if (it == isi.end())
                return -1;
            if (it->second.size() <= capacity)
                for (size_t i = 0; i < it->second.size(); ++i)
                    buffer[i] = it->second[i];
            return (int)it->second.size();
        }
        bool write(const char *key, const uint8_t *data, size_t length) override
        {
            ++jumlahTulis;
            if (gagalTulis)
                return false;
            isi[key] = std::vector<uint8_t>(data, data + length);
            if (rusakkanSaatTulis)
                isi[key][3] ^= 0x01;
            return true;
        }
    };

    constexpr uint32_t SELANG = 10000;

    struct Fixture
    {
        FakeLock lock;
        FakeBlobs blobs;
        CounterStore counters{lock};
        CounterPersistence p{blobs, counters, "state", SELANG};
    };
} // namespace

void setUp() {}
void tearDown() {}

// ---------- CounterCodec ----------
void test_crc32_vektor_baku()
{
    const uint8_t d[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, CounterCodec::crc32(d, sizeof(d)));
    TEST_ASSERT_EQUAL_HEX32(0u, CounterCodec::crc32(d, 0));
}
void test_codec_bolak_balik_termasuk_nilai_batas()
{
    const uint32_t nilai[][2] = {{0, 0}, {1, 2}, {0xFFFFFFFFu, 0}, {0, 0xFFFFFFFFu}, {123456789u, 987654321u}};
    for (const auto &n : nilai)
    {
        uint8_t b[CounterCodec::SIZE];
        CounterCodec::encode(n[0], n[1], b);
        uint32_t h = 7, m = 7;
        TEST_ASSERT_TRUE(CounterCodec::decode(b, h, m));
        TEST_ASSERT_EQUAL_UINT32(n[0], h);
        TEST_ASSERT_EQUAL_UINT32(n[1], m);
    }
}
void test_codec_menolak_setiap_byte_yang_diubah()
{
    uint8_t asli[CounterCodec::SIZE];
    CounterCodec::encode(1000, 2000, asli);
    for (size_t i = 0; i < CounterCodec::SIZE; ++i)
    {
        uint8_t b[CounterCodec::SIZE];
        memcpy(b, asli, sizeof(b));
        b[i] ^= 0x10;
        uint32_t h = 55, m = 66;
        TEST_ASSERT_FALSE_MESSAGE(CounterCodec::decode(b, h, m), "byte yang diubah harus ditolak");
        TEST_ASSERT_EQUAL_UINT32(55, h); // keluaran tidak disentuh saat gagal
        TEST_ASSERT_EQUAL_UINT32(66, m);
    }
}

void test_codec_menolak_penanda_atau_versi_lain_walau_crc_sah()
{
    // Blob milik hal lain / versi format lain yang CRC-nya benar tetap harus ditolak.
    for (int posisi = 0; posisi < 2; ++posisi)
    {
        uint8_t b[CounterCodec::SIZE];
        CounterCodec::encode(1, 2, b);
        b[posisi] = (uint8_t)'Z';
        const uint32_t crc = CounterCodec::crc32(b, 10); // hitung ulang agar CRC sah
        b[10] = (uint8_t)crc;
        b[11] = (uint8_t)(crc >> 8);
        b[12] = (uint8_t)(crc >> 16);
        b[13] = (uint8_t)(crc >> 24);
        uint32_t h = 0, m = 0;
        TEST_ASSERT_FALSE(CounterCodec::decode(b, h, m));
    }
}

// ---------- CounterStore::restore ----------
void test_restore_mengisi_nilai_tanpa_menandai_dirty()
{
    FakeLock l;
    CounterStore c(l);
    c.restore(11, 22);
    TEST_ASSERT_EQUAL_UINT32(11, c.snapshot().hasil);
    TEST_ASSERT_EQUAL_UINT32(22, c.snapshot().modal);
    TEST_ASSERT_FALSE(c.takeDirty());
    c.incrementHasil(); // sesudah restore, penghitungan lanjut dari nilai itu
    TEST_ASSERT_EQUAL_UINT32(12, c.snapshot().hasil);
}

// ---------- load ----------
void test_load_boot_pertama_not_found_dan_counter_tetap_nol()
{
    Fixture f;
    TEST_ASSERT_TRUE(f.p.load() == CounterLoadResult::NotFound);
    TEST_ASSERT_EQUAL_UINT32(0, f.counters.snapshot().hasil);
    TEST_ASSERT_FALSE(f.p.pending());
    TEST_ASSERT_EQUAL_INT(0, f.blobs.jumlahTulis); // memuat tidak menulis
}
void test_simpan_lalu_muat_di_boot_berikutnya()
{
    Fixture a;
    a.counters.restore(120, 345);
    a.p.noteChanged();
    TEST_ASSERT_TRUE(a.p.service(1000) == CounterSaveResult::Saved);

    FakeLock l2;
    CounterStore c2(l2);
    CounterPersistence p2(a.blobs, c2, "state", SELANG); // boot baru memakai penyimpanan yang sama
    TEST_ASSERT_TRUE(p2.load() == CounterLoadResult::Loaded);
    TEST_ASSERT_EQUAL_UINT32(120, c2.snapshot().hasil);
    TEST_ASSERT_EQUAL_UINT32(345, c2.snapshot().modal);
    TEST_ASSERT_FALSE(c2.takeDirty());
}
void test_load_data_rusak_dibiarkan_nol_dan_ditimpa_saat_simpan()
{
    Fixture f;
    uint8_t b[CounterCodec::SIZE];
    CounterCodec::encode(9, 9, b);
    b[5] ^= 0xFF; // CRC tidak cocok
    f.blobs.isi["state"] = std::vector<uint8_t>(b, b + sizeof(b));
    TEST_ASSERT_TRUE(f.p.load() == CounterLoadResult::Corrupt);
    TEST_ASSERT_EQUAL_UINT32(0, f.counters.snapshot().hasil);

    f.counters.incrementHasil();
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(0) == CounterSaveResult::Saved);
    FakeLock l;
    CounterStore c(l);
    CounterPersistence p(f.blobs, c, "state", SELANG);
    TEST_ASSERT_TRUE(p.load() == CounterLoadResult::Loaded);
    TEST_ASSERT_EQUAL_UINT32(1, c.snapshot().hasil);
}
void test_load_panjang_salah_dan_penanda_salah_dianggap_rusak()
{
    for (size_t panjang : {(size_t)1, CounterCodec::SIZE - 1, CounterCodec::SIZE + 1, (size_t)200})
    {
        Fixture f;
        f.blobs.isi["state"] = std::vector<uint8_t>(panjang, 0x43);
        TEST_ASSERT_TRUE(f.p.load() == CounterLoadResult::Corrupt);
        TEST_ASSERT_EQUAL_UINT32(0, f.counters.snapshot().hasil);
    }
    Fixture g;
    uint8_t b[CounterCodec::SIZE];
    CounterCodec::encode(5, 5, b);
    b[1] = '2'; // versi lain
    g.blobs.isi["state"] = std::vector<uint8_t>(b, b + sizeof(b));
    TEST_ASSERT_TRUE(g.p.load() == CounterLoadResult::Corrupt);
}

// ---------- service ----------
void test_tanpa_perubahan_tidak_menulis()
{
    Fixture f;
    TEST_ASSERT_TRUE(f.p.service(0) == CounterSaveResult::Nothing);
    TEST_ASSERT_TRUE(f.p.service(999999) == CounterSaveResult::Nothing);
    TEST_ASSERT_EQUAL_INT(0, f.blobs.jumlahTulis);
}
void test_perubahan_pertama_langsung_disimpan_tanpa_menunggu_selang()
{
    Fixture f;
    f.counters.incrementHasil();
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(50) == CounterSaveResult::Saved);
    TEST_ASSERT_FALSE(f.p.pending());
}
void test_penulisan_dibatasi_satu_per_selang()
{
    Fixture f;
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(1000) == CounterSaveResult::Saved);
    f.counters.incrementHasil();
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(1000 + SELANG - 1) == CounterSaveResult::Nothing); // satu ms sebelum selang
    TEST_ASSERT_TRUE(f.p.pending());
    TEST_ASSERT_TRUE(f.p.service(1000 + SELANG) == CounterSaveResult::Saved); // tepat pada selang
    TEST_ASSERT_EQUAL_INT(2, f.blobs.jumlahTulis);
}
void test_selang_benar_saat_millis_melewati_batas_32_bit()
{
    Fixture f;
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(0xFFFFFFF0u) == CounterSaveResult::Saved);
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(5) == CounterSaveResult::Nothing);    // baru 21 ms berlalu
    TEST_ASSERT_TRUE(f.p.service(9983) == CounterSaveResult::Nothing); // 9999 ms berlalu: 1 ms kurang dari selang
    TEST_ASSERT_TRUE(f.p.service(0xFFFFFFF0u + SELANG) == CounterSaveResult::Saved);
}
void test_selang_benar_sebelum_batas_32_bit_walau_batas_selang_melewatinya()
{
    Fixture f;
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(0xFFFFFFF0u) == CounterSaveResult::Saved);
    f.p.noteChanged();
    // 8 ms kemudian, masih sebelum batas 32 bit, padahal (terakhir + selang) sudah melewatinya.
    TEST_ASSERT_TRUE(f.p.service(0xFFFFFFF8u) == CounterSaveResult::Nothing);
}
void test_yang_disimpan_adalah_nilai_terbaru_saat_menulis()
{
    Fixture f;
    f.counters.incrementHasil();
    f.p.noteChanged();
    f.counters.incrementHasil(); // masuk setelah noteChanged, sebelum service
    f.counters.incrementModal();
    TEST_ASSERT_TRUE(f.p.service(0) == CounterSaveResult::Saved);
    FakeLock l;
    CounterStore c(l);
    CounterPersistence p(f.blobs, c, "state", SELANG);
    p.load();
    TEST_ASSERT_EQUAL_UINT32(2, c.snapshot().hasil);
    TEST_ASSERT_EQUAL_UINT32(1, c.snapshot().modal);
}
void test_reset_ke_nol_ikut_tersimpan()
{
    Fixture f;
    f.counters.restore(500, 600);
    f.p.noteChanged();
    f.p.service(0);
    f.counters.reset(true, true); // START/STOP/tombol reset
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(SELANG) == CounterSaveResult::Saved);
    FakeLock l;
    CounterStore c(l);
    CounterPersistence p(f.blobs, c, "state", SELANG);
    TEST_ASSERT_TRUE(p.load() == CounterLoadResult::Loaded);
    TEST_ASSERT_EQUAL_UINT32(0, c.snapshot().hasil);
    TEST_ASSERT_EQUAL_UINT32(0, c.snapshot().modal);
}
void test_gagal_tulis_tetap_tertunda_dan_dicoba_lagi_setelah_selang()
{
    Fixture f;
    f.blobs.gagalTulis = true;
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(0) == CounterSaveResult::Failed);
    TEST_ASSERT_TRUE(f.p.pending());
    TEST_ASSERT_TRUE(f.p.service(SELANG - 1) == CounterSaveResult::Nothing); // tidak menghajar flash
    f.blobs.gagalTulis = false;
    TEST_ASSERT_TRUE(f.p.service(SELANG) == CounterSaveResult::Saved);
    TEST_ASSERT_FALSE(f.p.pending());
}
void test_pembacaan_ulang_berbeda_dianggap_gagal()
{
    Fixture f;
    f.blobs.rusakkanSaatTulis = true; // write "berhasil" tetapi isinya tidak sama
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(0) == CounterSaveResult::Failed);
    TEST_ASSERT_TRUE(f.p.pending());
}

// ---------- flush ----------
void test_flush_menyimpan_sekarang_tanpa_menunggu_selang()
{
    Fixture f;
    f.p.noteChanged();
    f.p.service(0); // simpan pertama
    f.counters.incrementHasil();
    f.p.noteChanged();
    TEST_ASSERT_TRUE(f.p.service(1) == CounterSaveResult::Nothing); // masih dalam selang
    TEST_ASSERT_TRUE(f.p.flush());                                  // restart terkendali: jangan tunggu
    TEST_ASSERT_FALSE(f.p.pending());
    FakeLock l;
    CounterStore c(l);
    CounterPersistence p(f.blobs, c, "state", SELANG);
    p.load();
    TEST_ASSERT_EQUAL_UINT32(1, c.snapshot().hasil);
}
void test_flush_tanpa_yang_tertunda_tidak_menulis()
{
    Fixture f;
    TEST_ASSERT_TRUE(f.p.flush());
    TEST_ASSERT_EQUAL_INT(0, f.blobs.jumlahTulis);
}
void test_flush_melaporkan_kegagalan()
{
    Fixture f;
    f.blobs.gagalTulis = true;
    f.p.noteChanged();
    TEST_ASSERT_FALSE(f.p.flush());
    TEST_ASSERT_TRUE(f.p.pending());
}

void test_kode_hasil_muat_untuk_log()
{
    TEST_ASSERT_EQUAL_STRING("LOADED", counterLoadResultCode(CounterLoadResult::Loaded));
    TEST_ASSERT_EQUAL_STRING("NOT_FOUND", counterLoadResultCode(CounterLoadResult::NotFound));
    TEST_ASSERT_EQUAL_STRING("CORRUPT", counterLoadResultCode(CounterLoadResult::Corrupt));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_crc32_vektor_baku);
    RUN_TEST(test_codec_bolak_balik_termasuk_nilai_batas);
    RUN_TEST(test_codec_menolak_setiap_byte_yang_diubah);
    RUN_TEST(test_codec_menolak_penanda_atau_versi_lain_walau_crc_sah);
    RUN_TEST(test_restore_mengisi_nilai_tanpa_menandai_dirty);
    RUN_TEST(test_load_boot_pertama_not_found_dan_counter_tetap_nol);
    RUN_TEST(test_simpan_lalu_muat_di_boot_berikutnya);
    RUN_TEST(test_load_data_rusak_dibiarkan_nol_dan_ditimpa_saat_simpan);
    RUN_TEST(test_load_panjang_salah_dan_penanda_salah_dianggap_rusak);
    RUN_TEST(test_tanpa_perubahan_tidak_menulis);
    RUN_TEST(test_perubahan_pertama_langsung_disimpan_tanpa_menunggu_selang);
    RUN_TEST(test_penulisan_dibatasi_satu_per_selang);
    RUN_TEST(test_selang_benar_saat_millis_melewati_batas_32_bit);
    RUN_TEST(test_selang_benar_sebelum_batas_32_bit_walau_batas_selang_melewatinya);
    RUN_TEST(test_yang_disimpan_adalah_nilai_terbaru_saat_menulis);
    RUN_TEST(test_reset_ke_nol_ikut_tersimpan);
    RUN_TEST(test_gagal_tulis_tetap_tertunda_dan_dicoba_lagi_setelah_selang);
    RUN_TEST(test_pembacaan_ulang_berbeda_dianggap_gagal);
    RUN_TEST(test_flush_menyimpan_sekarang_tanpa_menunggu_selang);
    RUN_TEST(test_flush_tanpa_yang_tertunda_tidak_menulis);
    RUN_TEST(test_flush_melaporkan_kegagalan);
    RUN_TEST(test_kode_hasil_muat_untuk_log);
    return UNITY_END();
}