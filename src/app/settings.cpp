#include "app/settings.hpp"

#include <cstddef>
#include <cstdio>
#include <cstring>

#include "app/math_problems.hpp"
#include "hardware/flash.h"
#include "pico/flash.h"
#include "pico/stdlib.h"

#if __has_include("config.h")
// Optional, gitignored: a developer's own network and location, so a freshly
// flashed board does not have to be set up by knob every time. The box does
// not need it — anything here is only the starting value of a setting.
#include "config.h"
#endif

namespace app {
namespace {

constexpr uint32_t kMagic = 0x42535349;  // "ISSB"
constexpr uint32_t kVersion = 2;

// How long the saved settings were in each version. A newer version only ever
// adds on at the end, so an older copy is the beginning of a newer one: it is
// read back over the defaults, and what it is too old to have keeps those.
constexpr uint32_t kLength[kVersion + 1] = {0, 272, 288};

// A saved copy is only accepted at its version's length, and it is read back
// byte for byte. So anything that moves a field throws away what is saved on
// every box in use — the WiFi password that was typed in with a knob included.
// If one of these fires, put the new field on the end
// with a new version and its length added above.
static_assert(sizeof(Settings) == kLength[kVersion], "the saved settings changed size");
static_assert(offsetof(Settings, timer_seconds) == 98, "timer_seconds is not in the old padding");
static_assert(offsetof(Settings, latitude_deg) == 100, "the saved settings moved");
static_assert(offsetof(Settings, clock_theme) == 111, "clock_theme is not in the old padding");
static_assert(offsetof(Settings, utc_offset_min) == 112, "the saved settings moved");
static_assert(offsetof(Settings, tle_line2) == 195, "the saved settings moved");
static_assert(offsetof(Settings, night_mode) == 265, "night_mode is not in the old padding");
static_assert(offsetof(Settings, alarm_tone) == 266, "alarm_tone is not in the old padding");
static_assert(offsetof(Settings, flags) == 267, "flags is not in the old padding");
static_assert(offsetof(Settings, tle_fetched) == 268, "the saved settings moved");
static_assert(offsetof(Settings, night_from_hour) == kLength[1], "version 2 does not start where 1 ended");
static_assert(offsetof(Settings, button_lamp) == 276, "button_lamp is not in the old spare bytes");
static_assert(offsetof(Settings, math_level) == 277, "math_level is not in the old spare bytes");
static_assert(offsetof(Settings, math_stars) == 278, "math_stars is not in the old spare bytes");
static_assert(offsetof(Settings, last_event_time) == 280, "last_event_time is not in the old spare bytes");
static_assert(offsetof(Settings, clock_face) == 287, "clock_face is not the old spare byte");

// The two sectors, counted back from the end of flash. The very last two are
// left alone: the SDK's Bluetooth stack keeps its pairing keys there, and
// although nothing here uses Bluetooth today, that is not a trap to leave for
// whoever adds it.
constexpr uint32_t kSlotOffset[2] = {
    PICO_FLASH_SIZE_BYTES - 4 * FLASH_SECTOR_SIZE,
    PICO_FLASH_SIZE_BYTES - 3 * FLASH_SECTOR_SIZE,
};

struct Header {
    uint32_t magic;
    uint32_t version;
    uint32_t sequence;  // higher is newer
    uint32_t length;    // of the payload
    uint32_t crc;       // of the payload
};

// Header plus payload, rounded up to whole flash pages.
constexpr size_t kRecordSize =
    ((sizeof(Header) + sizeof(Settings) + FLASH_PAGE_SIZE - 1) / FLASH_PAGE_SIZE) * FLASH_PAGE_SIZE;
static_assert(kRecordSize <= FLASH_SECTOR_SIZE, "settings no longer fit in one flash sector");

uint32_t crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

const Header *slot_header(int slot) {
    return reinterpret_cast<const Header *>(XIP_BASE + kSlotOffset[slot]);
}

// This version's copy, or an older one at its own length. A newer one, from
// firmware later than this, is not read: it may mean something else.
bool slot_valid(int slot) {
    const Header *h = slot_header(slot);
    if (h->magic != kMagic || h->version < 1 || h->version > kVersion) return false;
    if (h->length != kLength[h->version]) return false;
    const uint8_t *payload = reinterpret_cast<const uint8_t *>(h) + sizeof(Header);
    return crc32(payload, h->length) == h->crc;
}

struct WriteJob {
    uint32_t       offset;
    const uint8_t *data;
};

// Runs with interrupts off and nothing else touching flash. It must not call
// anything that lives in flash itself — which is why the record is assembled
// beforehand and this does only the two ROM-backed operations.
void write_job(void *param) {
    const WriteJob *job = static_cast<const WriteJob *>(param);
    flash_range_erase(job->offset, FLASH_SECTOR_SIZE);
    flash_range_program(job->offset, job->data, kRecordSize);
}

}  // namespace

void SettingsStore::set_defaults() {
    memset(&data_, 0, sizeof(data_));

#ifdef WIFI_SSID
    // The example file's placeholders are not a network.
    if (strcmp(WIFI_SSID, "your-network") != 0) {
        strncpy(data_.wifi_ssid, WIFI_SSID, sizeof(data_.wifi_ssid) - 1);
        strncpy(data_.wifi_password, WIFI_PASSWORD, sizeof(data_.wifi_password) - 1);
    }
#endif

#ifdef HOME_LATITUDE
    data_.latitude_deg = static_cast<float>(HOME_LATITUDE);
    data_.longitude_deg = static_cast<float>(HOME_LONGITUDE);
#else
    data_.latitude_deg = 46.948f;  // Bern, as good a starting guess as any
    data_.longitude_deg = 7.447f;
#endif
    data_.altitude_m = 540;
    data_.location_set = false;

#ifdef HOME_UTC_OFFSET
    data_.utc_offset_min = static_cast<int16_t>(HOME_UTC_OFFSET * 60);
#else
    data_.utc_offset_min = 60;
#endif
    data_.dst_rule = 1;  // Europe

    data_.alarm_hour = 7;
    data_.alarm_minute = 0;
    data_.alarm_on = false;

    data_.volume = 2;
    data_.iss_alert = static_cast<uint8_t>(IssAlert::kDaytime);

    data_.ring_offset = 0;
    data_.ring_reversed = false;

    data_.night_from_hour = 23;
    data_.night_to_hour = 6;

#if defined(BIRTHDAY_DAY) && defined(BIRTHDAY_MONTH)
    data_.birthday_day = BIRTHDAY_DAY;
    data_.birthday_month = BIRTHDAY_MONTH;
#endif
}

bool SettingsStore::load() {
    const bool ok0 = slot_valid(0);
    const bool ok1 = slot_valid(1);

    int slot = -1;
    if (ok0 && ok1) {
        // Signed difference, so the comparison still works when the counter
        // eventually wraps.
        slot = static_cast<int32_t>(slot_header(1)->sequence - slot_header(0)->sequence) > 0 ? 1 : 0;
    } else if (ok0) {
        slot = 0;
    } else if (ok1) {
        slot = 1;
    }

    if (slot < 0) {
        set_defaults();
        sequence_ = 0;
        current_slot_ = -1;
        return false;
    }

    // Defaults first, for whatever a copy from older firmware is too old to
    // have; then the copy over them. It goes back to flash as this version
    // the next time anything is saved.
    const Header *h = slot_header(slot);
    set_defaults();
    memcpy(&data_, reinterpret_cast<const uint8_t *>(h) + sizeof(Header), h->length);
    sequence_ = h->sequence;
    current_slot_ = slot;
    if (h->version != kVersion) {
        printf("settings: carried over from version %lu\n", static_cast<unsigned long>(h->version));
    }

    // Hours out of range would be no night at all, or a night that never ends.
    if (data_.night_from_hour > 23) data_.night_from_hour = 23;
    if (data_.night_to_hour > 23) data_.night_to_hour = 6;
    if (data_.button_lamp >= kButtonLampChoices) data_.button_lamp = 0;
    if (data_.math_level >= maths::kLevels) data_.math_level = 0;
    if (data_.birthday_month < 1 || data_.birthday_month > 12 || data_.birthday_day > 31) {
        data_.birthday_day = 0;
        data_.birthday_month = 0;
    }

    // Strings read back from flash are trusted to be terminated nowhere else.
    data_.wifi_ssid[sizeof(data_.wifi_ssid) - 1] = '\0';
    data_.wifi_password[sizeof(data_.wifi_password) - 1] = '\0';
    data_.tle_line1[sizeof(data_.tle_line1) - 1] = '\0';
    data_.tle_line2[sizeof(data_.tle_line2) - 1] = '\0';
    return true;
}

bool SettingsStore::save() {
    static uint8_t record[kRecordSize];
    memset(record, 0xFF, sizeof(record));

    Header h;
    h.magic = kMagic;
    h.version = kVersion;
    h.sequence = sequence_ + 1;
    h.length = sizeof(Settings);
    h.crc = crc32(reinterpret_cast<const uint8_t *>(&data_), sizeof(Settings));
    memcpy(record, &h, sizeof(h));
    memcpy(record + sizeof(h), &data_, sizeof(Settings));

    const int target = current_slot_ == 0 ? 1 : 0;
    WriteJob  job{kSlotOffset[target], record};

    const int rc = flash_safe_execute(write_job, &job, 500);
    if (rc != PICO_OK || !slot_valid(target)) {
        printf("settings: save FAILED (rc %d)\n", rc);
        return false;
    }
    sequence_ = h.sequence;
    current_slot_ = target;
    return true;
}

void SettingsStore::reset() {
    set_defaults();
    save();
}

}  // namespace app
