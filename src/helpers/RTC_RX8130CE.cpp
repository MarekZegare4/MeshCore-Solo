#include "RTC_RX8130CE.h"
#include "RTClib.h"


static bool validBcdRange(uint8_t b, uint8_t lo, uint8_t hi) {
    if ((b & 0x0F) > 9 || (b >> 4) > 9) return false;
    uint8_t v = (uint8_t)((b >> 4) * 10 + (b & 0x0F));
    return v >= lo && v <= hi;
}

bool RTC_RX8130CE::writeReg(uint8_t reg, uint8_t val) {
    if (!i2c_dev) return false;
    uint8_t buf[2] = { reg, val };
    return i2c_dev->write(buf, sizeof(buf));
}

bool RTC_RX8130CE::clearVlf(bool wait_for_osc) {
    uint8_t flag_reg = 0x1D, flags = 0;
    const int max_attempts = wait_for_osc ? 55 : 1; // up to ~1.1 s covering t_STA (1.0 s max)
    for (int i = 0; i < max_attempts; i++) {
       if (!writeReg(0x1D, 0x00)) return false;
       if (!i2c_dev->write_then_read(&flag_reg, 1, &flags, 1, false)) return false;
       if ((flags & 0x02) == 0) return true;
       if (wait_for_osc && i + 1 < max_attempts) delay(20);
    }
    return false;
}

bool RTC_RX8130CE::stop(bool stop) {
    return writeReg(0x1E, stop ? 0x40 : 0x00);
}

bool RTC_RX8130CE::begin(TwoWire *wire) {
    if (i2c_dev) {
       delete i2c_dev;
       i2c_dev = nullptr;
    }
    _time_invalid = false;
    _stopped = false;
    if (!wire) {
       return false;
    }

    i2c_dev = new Adafruit_I2CDevice(this->_addr, wire);
    if (!i2c_dev->begin(false)) {
       delete i2c_dev;
       i2c_dev = nullptr;
       return false;
    }

    // Dummy read (ignoring ACK/NACK per Epson ETM50E-10 Fig. 42) then real read of Flag Register (0x1D).
    uint8_t flag_reg = 0x1D, dummy = 0, flags = 0;
    (void)i2c_dev->write_then_read(&flag_reg, 1, &dummy, 1, false);
    bool ok = i2c_dev->write_then_read(&flag_reg, 1, &flags, 1, false);

    // Preserve VLF (bit 1) in hardware via W0C until setTime() writes a valid clock,
    // and reject reads in getTime() while VLF was set on boot.
    _time_invalid = (flags & 0x02) != 0;

    /*
     * Digital offset register (0x30):
     *   [7]   DTE: 0 -> disabled
     *   [6:0] L7-L1: 0 -> no offset
     */
    ok = ok && writeReg(0x30, 0x00);

    /*
     * Extension Register (0x1C):
     *   [7:6] FSEL: 0 -> 0
     *   [5]   USEL: 0 -> 0
     *   [4]   TE: 0 -> timer disabled
     *   [3]   WADA: 0 -> 0
     *   [2:0] TSEL: 0 -> 0
     */
    ok = ok && writeReg(0x1C, 0x00);

    /*
     * Flag Register (0x1D): W0C clear VBLF/UF/TF/AF/RSF/VBFF; keep VLF (bit 1)
     * untouched until setTime() writes valid time registers.
     */
    ok = ok && writeReg(0x1D, 0x02);

    /*
     * Control Register 0 (0x1E):
     *   [7] TEST: 0, [6] STOP: 0, [5:0] interrupts/timestamp off
     */
    ok = ok && writeReg(0x1E, 0x00);

    /*
     * Control Register 1 (0x1F):
     *   [7:6] SMPTSEL: 0 -> 0
     *   [5]   CHGEN: 0 -> backup charging off (safe for primary cells and VBAT rails)
     *   [4]   INIEN: 1 -> enable automatic VDD -> VBAT backup power switchover
     *   [3]   0
     *   [2]   RSVSEL: 0
     *   [1:0] BFVSEL: 0
     */
    ok = ok && writeReg(0x1F, 0x10);

    if (!ok) {
       delete i2c_dev;
       i2c_dev = nullptr;
       _time_invalid = false;
       return false;
    }

    return true;
}

bool RTC_RX8130CE::setTime(struct tm *t) {
    if (!i2c_dev || !t) return false;
    int sec = t->tm_sec == 60 ? 59 : t->tm_sec;  // clamp POSIX leap second
    if (sec < 0 || sec > 59 || t->tm_min < 0 || t->tm_min > 59 ||
        t->tm_hour < 0 || t->tm_hour > 23 || t->tm_mday < 1 || t->tm_mday > 31 ||
        t->tm_mon < 0 || t->tm_mon > 11 || t->tm_year < 100 || t->tm_year > 199) {
       return false;
    }
    uint8_t yr = (uint8_t)(t->tm_year - 100);

    // Per Epson ETM50E-10 Fig. 42, after cold POR VLF ignores 0-writes until
    // crystal startup completes (t_STA <= 1.0 s). Wait for VLF=0 and re-latch
    // Control Register 1 (INIEN=1, CHGEN=0) before writing time registers.
    if (_time_invalid) {
       if (!clearVlf(true) || !writeReg(0x1F, 0x10)) return false;
    }

    uint8_t buf[8];
    buf[0] = 0x10;
    buf[1] = bin2bcd((uint8_t)sec) & 0x7F;
    buf[2] = bin2bcd((uint8_t)t->tm_min) & 0x7F;
    buf[3] = bin2bcd((uint8_t)t->tm_hour) & 0x3F;
    buf[4] = (unsigned)t->tm_wday < 7 ? (uint8_t)(1u << t->tm_wday) : 1u;  // one-hot weekday bitmap
    buf[5] = bin2bcd((uint8_t)t->tm_mday) & 0x3F;
    buf[6] = bin2bcd((uint8_t)(t->tm_mon + 1)) & 0x1F;
    buf[7] = bin2bcd((uint8_t)yr);

    bool ok = this->stop(true) && i2c_dev->write(buf, sizeof(buf));
    bool resumed = this->stop(false) || this->stop(false);
    _stopped = !resumed;
    if (!ok || !resumed) return false;

    if (!clearVlf(false)) return false;   // verify VLF stays clear once valid time is running
    _time_invalid = false;
    return true;
}

void RTC_RX8130CE::adjust(DateTime dt) {
   if (!dt.isValid()) return;
   struct tm atv = {};
   atv.tm_year = dt.year() - 1900;
   atv.tm_mon  = dt.month() - 1;
   atv.tm_mday = dt.day();
   atv.tm_wday = dt.dayOfTheWeek();
   atv.tm_hour = dt.hour();
   atv.tm_min  = dt.minute();
   atv.tm_sec  = dt.second();

   this->setTime(&atv);
}

// DateTime::isValid() checks that the decoded fields round-trip as a real date,
// so a failed read or uninitialized chip (e.g. cold boot where the RX8130CE
// holds garbage) give DateTime(), the "no time set" 2000-01-01.
DateTime RTC_RX8130CE::now() {
   struct tm atv;
   if (!this->getTime(&atv)) return DateTime();

   DateTime dt(atv.tm_year + 1900, atv.tm_mon + 1, atv.tm_mday,
               atv.tm_hour, atv.tm_min, atv.tm_sec);
   return dt.isValid() ? dt : DateTime();
}

bool RTC_RX8130CE::getUnixtime(uint32_t& out) {
   struct tm atv;
   if (!this->getTime(&atv)) return false;

   DateTime dt(atv.tm_year + 1900, atv.tm_mon + 1, atv.tm_mday,
               atv.tm_hour, atv.tm_min, atv.tm_sec);
   if (!dt.isValid()) return false;
   out = dt.unixtime();
   return true;
}

uint32_t RTC_RX8130CE::unixtime() {
   return this->now().unixtime();
}

bool RTC_RX8130CE::getTime(struct tm *t) {
    if (!i2c_dev || !t) return false;
    if (_stopped) {
       if (!this->stop(false)) return false;
       _stopped = false;
    }
    if (_time_invalid) return false;
    uint8_t reg = 0x10;
    uint8_t buff[7] = {};

    if (!i2c_dev->write_then_read(&reg, 1, buff, 7, false)) {
        return false;
    }

    uint8_t sec = buff[0] & 0x7F;
    uint8_t min = buff[1] & 0x7F;
    uint8_t hr  = buff[2] & 0x3F;
    uint8_t wd  = buff[3] & 0x7F;
    uint8_t day = buff[4] & 0x3F;
    uint8_t mon = buff[5] & 0x1F;
    uint8_t yr  = buff[6];
    if (!validBcdRange(sec, 0, 59) || !validBcdRange(min, 0, 59) ||
        !validBcdRange(hr, 0, 23)  || !validBcdRange(day, 1, 31) ||
        !validBcdRange(mon, 1, 12) || !validBcdRange(yr, 0, 99)) {
        return false;
    }

    t->tm_sec =  bcd2bin(sec);
    t->tm_min =  bcd2bin(min);
    t->tm_hour = bcd2bin(hr);
    t->tm_wday = wd ? __builtin_ctz(wd) : 0;
    t->tm_mday = bcd2bin(day);
    t->tm_mon =  bcd2bin(mon) - 1;
    t->tm_year = bcd2bin(yr) + 100;

    return true;
}

bool RTC_RX8130CE::writeRAM(uint8_t address, uint8_t value) {
    return this->writeRAM(address, &value, 1);
}

// The user RAM is 4 bytes, registers 0x20-0x23: an address past it is refused
// and a length running off its end is cut to what fits.
size_t RTC_RX8130CE::writeRAM(uint8_t address, uint8_t *value, size_t len) {
    if (!i2c_dev || !value || address >= RAM_SIZE || len == 0) {
        return 0;
    }

    if (len > (size_t)(RAM_SIZE - address)) {
        len = RAM_SIZE - address;
    }

    uint8_t buf[1 + RAM_SIZE];
    buf[0] = 0x20 + address;
    for (size_t i = 0; i < len; i++) {
       buf[1 + i] = value[i];
    }

    return i2c_dev->write(buf, len + 1) ? len : 0;
}

bool RTC_RX8130CE::readRAM(uint8_t address, uint8_t *value, size_t len) {
    uint8_t real_address = 0x20 + address;

    if (!i2c_dev || !value || address >= RAM_SIZE) {
        return false;
    }

    if (len == 0) {
        return true;
    }

    if (len > (size_t)(RAM_SIZE - address)) {
        len = RAM_SIZE - address;
    }

    return i2c_dev->write_then_read(&real_address, 1, value, len, false);
}

uint8_t RTC_RX8130CE::readRAM(uint8_t address) {
    uint8_t value = 0xFF;
    this->readRAM(address, &value, 1);
    return value;
}
