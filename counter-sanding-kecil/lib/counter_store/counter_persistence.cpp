#include "counter_persistence.h"
#include <string.h>
#include "counter_codec.h"

const char *counterLoadResultCode(CounterLoadResult result)
{
    switch (result)
    {
    case CounterLoadResult::Loaded:
        return "LOADED";
    case CounterLoadResult::NotFound:
        return "NOT_FOUND";
    case CounterLoadResult::Corrupt:
        return "CORRUPT";
    }
    return "?";
}

CounterPersistence::CounterPersistence(IBlobStore &blobs, CounterStore &counters, const char *key,
                                       uint32_t minIntervalMs)
    : blobs_(blobs), counters_(counters), key_(key), minIntervalMs_(minIntervalMs),
      pending_(false), pernahMencoba_(false), percobaanTerakhirMs_(0) {}

CounterLoadResult CounterPersistence::load()
{
    uint8_t buffer[CounterCodec::SIZE];
    const int n = blobs_.read(key_, buffer, sizeof(buffer));
    if (n < 0)
        return CounterLoadResult::NotFound;
    if (n != (int)CounterCodec::SIZE)
        return CounterLoadResult::Corrupt;

    uint32_t hasil = 0;
    uint32_t modal = 0;
    if (!CounterCodec::decode(buffer, hasil, modal))
        return CounterLoadResult::Corrupt;

    counters_.restore(hasil, modal);
    return CounterLoadResult::Loaded;
}

bool CounterPersistence::tulisSekarang()
{
    const CounterSnapshot s = counters_.snapshot();

    uint8_t tulis[CounterCodec::SIZE];
    CounterCodec::encode(s.hasil, s.modal, tulis);
    if (!blobs_.write(key_, tulis, sizeof(tulis)))
        return false;

    // Bukti: baca ulang dan bandingkan, bukan percaya pada nilai kembalian write.
    uint8_t baca[CounterCodec::SIZE];
    if (blobs_.read(key_, baca, sizeof(baca)) != (int)CounterCodec::SIZE)
        return false;
    if (memcmp(tulis, baca, sizeof(tulis)) != 0)
        return false;

    pending_ = false;
    return true;
}

CounterSaveResult CounterPersistence::service(uint32_t nowMs)
{
    if (!pending_)
        return CounterSaveResult::Nothing;
    // Selisih unsigned tetap benar walau millis() melewati batas 32 bit.
    if (pernahMencoba_ && (uint32_t)(nowMs - percobaanTerakhirMs_) < minIntervalMs_)
        return CounterSaveResult::Nothing;

    pernahMencoba_ = true;
    percobaanTerakhirMs_ = nowMs; // gagal pun menunggu satu selang, agar flash tidak dihajar
    return tulisSekarang() ? CounterSaveResult::Saved : CounterSaveResult::Failed;
}

bool CounterPersistence::flush()
{
    if (!pending_)
        return true;
    return tulisSekarang();
}