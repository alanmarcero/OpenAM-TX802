#include "HD63B03Y.h"

namespace tx802 {

HD63B03Y::HD63B03Y() {
    iram_.fill(0);
    regs_.fill(0);
}

void HD63B03Y::setBusCallbacks(ReadBusFn r, WriteBusFn w) {
    readBus_ = std::move(r);
    writeBus_ = std::move(w);
}

void HD63B03Y::setFastMemory(const uint8_t* rom8000, uint8_t* sram2000,
                             const uint8_t* bank6000Read, uint8_t* bank6000Write) noexcept {
    fastRom8000_ = rom8000;
    fastSram2000_ = sram2000;
    fastBank6000Read_ = bank6000Read;
    fastBank6000Write_ = bank6000Write;
}

void HD63B03Y::setPortCallbacks(PortReadFn pr, PortWriteFn pw) {
    portRead_ = std::move(pr);
    portWrite_ = std::move(pw);
}

void HD63B03Y::setSciTxCallback(SciTxFn tx) {
    sciTx_ = std::move(tx);
}

void HD63B03Y::reset() {
    a_ = 0;
    b_ = 0;
    x_ = 0;
    sp_ = 0x013F;
    ccr_ = FLAG_FIXED | FLAG_I;
    sleeping_ = false;
    waiting_ = false;
    trapped_ = false;
    totalCycles_ = 0;

    regs_.fill(0);
    frc_ = 0;
    ocr1_ = 0xFFFF;
    ocr2_ = 0xFFFF;
    icr_ = 0;
    tcsr1_ = 0;
    tcsr2_ = 0;
    tcsr3_ = 0;
    tcsr1ReadWhileOcf1_ = false;
    tcsr1ReadWhileTof_ = false;

    rmcr_ = 0;
    trcsr1_ = 0x20; // TDRE=1
    rdr_ = 0;
    tdr_ = 0;
    trcsrReadWhileRdrf_ = false;
    trcsrReadWhileTdre_ = false;
    sciTxCountdown_ = 0;

    p6csr_ = 0x80; // Sub-CPU ready (IS3F=1)

    pc_ = readWord(0xFFFE);
}

void HD63B03Y::setPort6Ack(bool ready) {
    if (ready)
        p6csr_ |= 0x80;
    else
        p6csr_ &= 0x7F;
}

bool HD63B03Y::receiveSciByte(uint8_t byte) {
    // Only receive if Receiver Enable (RE, bit 3) is set
    if ((trcsr1_ & 0x08) == 0)
        return false;
    if ((trcsr1_ & 0x80) != 0) {
        // Overrun if firmware hasn't drained RDR yet
        return false;
    }
    rdr_ = byte;
    trcsr1_ |= 0x80; // Set RDRF
    return true;
}

uint8_t HD63B03Y::readInternalReg(uint8_t reg) {
    switch (reg) {
        case 0x08: // TCSR1
            if (tcsr1_ & 0x40) tcsr1ReadWhileOcf1_ = true;
            if (tcsr1_ & 0x20) tcsr1ReadWhileTof_ = true;
            return tcsr1_;
        case 0x09: // FRC high
            if (tcsr1ReadWhileTof_) {
                tcsr1_ &= static_cast<uint8_t>(~0x20);
                tcsr1ReadWhileTof_ = false;
            }
            frcLowLatch_ = static_cast<uint8_t>(frc_ & 0xFF);
            return static_cast<uint8_t>((frc_ >> 8) & 0xFF);
        case 0x0A: // FRC low
            return frcLowLatch_;
        case 0x0B: // OCR1 high
            return static_cast<uint8_t>((ocr1_ >> 8) & 0xFF);
        case 0x0C: // OCR1 low
            return static_cast<uint8_t>(ocr1_ & 0xFF);
        case 0x0D: // ICR high
            return static_cast<uint8_t>((icr_ >> 8) & 0xFF);
        case 0x0E: // ICR low
            return static_cast<uint8_t>(icr_ & 0xFF);
        case 0x0F: // TCSR2
            return tcsr2_;
        case 0x10: // RMCR
            return rmcr_;
        case 0x11: // TRCSR1
            if (trcsr1_ & 0xC0) trcsrReadWhileRdrf_ = true;
            if (trcsr1_ & 0x20) trcsrReadWhileTdre_ = true;
            return trcsr1_;
        case 0x12: // RDR
            if (trcsrReadWhileRdrf_) {
                trcsr1_ &= static_cast<uint8_t>(~0xC0); // Clear RDRF & ORFE
                trcsrReadWhileRdrf_ = false;
            }
            return rdr_;
        case 0x13: // TDR
            return tdr_;
        case 0x14: // RP5CR
            return regs_[0x14];
        case 0x15: // Port 5 Data Register
            if (portRead_) return portRead_(0x15);
            return regs_[0x15];
        case 0x17: // Port 6 Data Register
            if (portRead_) return portRead_(0x17);
            return regs_[0x17];
        case 0x19: // OCR2 high
            return static_cast<uint8_t>((ocr2_ >> 8) & 0xFF);
        case 0x1A: // OCR2 low
            return static_cast<uint8_t>(ocr2_ & 0xFF);
        case 0x1B: // TCSR3
            return tcsr3_;
        case 0x21: // Port 6 CSR
            return p6csr_;
        default:
            if (portRead_ && (reg <= 0x07 || reg == 0x18 || reg == 0x20))
                return portRead_(reg);
            return regs_[reg];
    }
}

void HD63B03Y::writeInternalReg(uint8_t reg, uint8_t val) {
    regs_[reg] = val;
    switch (reg) {
        case 0x08: // TCSR1 (bits 7..5 are read-only status flags; bits 4..0 writable)
            tcsr1_ = static_cast<uint8_t>((tcsr1_ & 0xE0) | (val & 0x1F));
            break;
        case 0x09: // FRC high write (latch)
            frcWriteHighLatch_ = val;
            frc_ = static_cast<uint16_t>((val << 8) | (frc_ & 0xFF));
            break;
        case 0x0A: // FRC low write
            frc_ = static_cast<uint16_t>((frcWriteHighLatch_ << 8) | val);
            break;
        case 0x0B: // OCR1 high
            ocr1_ = static_cast<uint16_t>((val << 8) | (ocr1_ & 0xFF));
            if (tcsr1ReadWhileOcf1_) {
                tcsr1_ &= static_cast<uint8_t>(~0x40);
                tcsr1ReadWhileOcf1_ = false;
            }
            break;
        case 0x0C: // OCR1 low
            ocr1_ = static_cast<uint16_t>((ocr1_ & 0xFF00) | val);
            if (tcsr1ReadWhileOcf1_) {
                tcsr1_ &= static_cast<uint8_t>(~0x40);
                tcsr1ReadWhileOcf1_ = false;
            }
            break;
        case 0x0F: // TCSR2
            tcsr2_ = static_cast<uint8_t>((tcsr2_ & 0xE0) | (val & 0x1F));
            break;
        case 0x10: // RMCR
            rmcr_ = val;
            break;
        case 0x11: // TRCSR1 (bits 7..5 read-only, bits 4..0 writable)
            trcsr1_ = static_cast<uint8_t>((trcsr1_ & 0xE0) | (val & 0x1F));
            break;
        case 0x13: // TDR
            tdr_ = val;
            if (trcsrReadWhileTdre_) {
                trcsr1_ &= static_cast<uint8_t>(~0x20); // Clear TDRE
                trcsrReadWhileTdre_ = false;
            }
            // MIDI 31,250 bps = 320 us/byte = 640 cycles at 2 MHz E-clock
            sciTxCountdown_ = 640;
            if (sciTx_) sciTx_(val);
            break;
        case 0x19:
            ocr2_ = static_cast<uint16_t>((val << 8) | (ocr2_ & 0xFF));
            break;
        case 0x1A:
            ocr2_ = static_cast<uint16_t>((ocr2_ & 0xFF00) | val);
            break;
        case 0x1B:
            tcsr3_ = val;
            break;
        case 0x21: // Port 6 CSR (bit 7 is read-only IS3F)
            p6csr_ = static_cast<uint8_t>((p6csr_ & 0x80) | (val & 0x7F));
            if (portWrite_) portWrite_(reg, val);
            break;
        default:
            if (portWrite_) portWrite_(reg, val);
            break;
    }
}

uint8_t HD63B03Y::readByte(uint16_t addr) {
    if (addr >= 0x8000 && fastRom8000_ != nullptr)
        return fastRom8000_[addr - 0x8000];
    if (addr < 0x0028)
        return readInternalReg(static_cast<uint8_t>(addr));
    if (addr >= 0x0040 && addr <= 0x013F)
        return iram_[addr - 0x0040];
    if (addr >= 0x2000 && addr < 0x6000 && fastSram2000_ != nullptr)
        return fastSram2000_[addr - 0x2000];
    if (addr >= 0x6000 && addr < 0x8000 && fastBank6000Read_ != nullptr)
        return fastBank6000Read_[addr - 0x6000];
    if (readBus_)
        return readBus_(addr);
    return 0xFF;
}

void HD63B03Y::writeByte(uint16_t addr, uint8_t val) {
    if (addr < 0x0028) {
        writeInternalReg(static_cast<uint8_t>(addr), val);
        return;
    }
    if (addr >= 0x0040 && addr <= 0x013F) {
        iram_[addr - 0x0040] = val;
        return;
    }
    if (addr >= 0x2000 && addr < 0x6000 && fastSram2000_ != nullptr) {
        fastSram2000_[addr - 0x2000] = val;
        return;
    }
    if (addr >= 0x6000 && addr < 0x8000 && fastBank6000Write_ != nullptr) {
        fastBank6000Write_[addr - 0x6000] = val;
        return;
    }
    if (addr >= 0x8000 && fastRom8000_ != nullptr)
        return;
    if (writeBus_)
        writeBus_(addr, val);
}

uint16_t HD63B03Y::readWord(uint16_t addr) {
    uint8_t hi = readByte(addr);
    uint8_t lo = readByte(static_cast<uint16_t>(addr + 1));
    return static_cast<uint16_t>((hi << 8) | lo);
}

void HD63B03Y::writeWord(uint16_t addr, uint16_t val) {
    writeByte(addr, static_cast<uint8_t>((val >> 8) & 0xFF));
    writeByte(static_cast<uint16_t>(addr + 1), static_cast<uint8_t>(val & 0xFF));
}

void HD63B03Y::pushByte(uint8_t val) {
    writeByte(sp_, val);
    --sp_;
}

uint8_t HD63B03Y::pullByte() {
    ++sp_;
    return readByte(sp_);
}

void HD63B03Y::pushWord(uint16_t val) {
    pushByte(static_cast<uint8_t>(val & 0xFF));
    pushByte(static_cast<uint8_t>((val >> 8) & 0xFF));
}

uint16_t HD63B03Y::pullWord() {
    uint8_t hi = pullByte();
    uint8_t lo = pullByte();
    return static_cast<uint16_t>((hi << 8) | lo);
}

void HD63B03Y::serviceInterrupt(uint16_t vector) {
    if (!waiting_) {
        pushWord(pc_);
        pushWord(x_);
        pushByte(a_);
        pushByte(b_);
        pushByte(ccr_);
    }
    waiting_ = false;
    sleeping_ = false;
    ccr_ |= FLAG_I;
    pc_ = readWord(vector);
}

void HD63B03Y::advanceTimersAndSci(uint32_t cycles) {
    totalCycles_ += cycles;

    // Advance Timer 1 Free-Running Counter and check OCR1 & Overflow
    uint32_t oldFrc = frc_;
    uint32_t newFrc = oldFrc + cycles;

    // Check if OCR1 was matched in (oldFrc, newFrc]
    uint32_t distToOcr1 = (static_cast<uint32_t>(ocr1_) - oldFrc) & 0xFFFF;
    if (distToOcr1 > 0 && distToOcr1 <= cycles) {
        tcsr1_ |= 0x40; // Set OCF1
    } else if (distToOcr1 == 0 && cycles >= 0x10000) {
        tcsr1_ |= 0x40;
    }

    if (newFrc >= 0x10000) {
        tcsr1_ |= 0x20; // Set TOF
    }
    frc_ = static_cast<uint16_t>(newFrc & 0xFFFF);

    // Advance SCI transmitter shift register
    if (sciTxCountdown_ > 0) {
        if (cycles >= sciTxCountdown_) {
            sciTxCountdown_ = 0;
            trcsr1_ |= 0x20; // TDRE = 1 (ready for next byte)
        } else {
            sciTxCountdown_ -= cycles;
        }
    }
}

bool HD63B03Y::checkInterrupts() {
    if ((ccr_ & FLAG_I) != 0)
        return false;

    // Priority order on HD63B03Y: ICF > OCF1 > TOF > SCI
    if ((tcsr1_ & 0x40) && (tcsr1_ & 0x08)) { // OCF1 & EOCI1
        serviceInterrupt(0xFFF4);
        return true;
    }
    if ((tcsr1_ & 0x20) && (tcsr1_ & 0x04)) { // TOF & ETOI
        serviceInterrupt(0xFFF2);
        return true;
    }
    bool sciRxIrq = ((trcsr1_ & 0xC0) != 0) && ((trcsr1_ & 0x10) != 0);
    bool sciTxIrq = ((trcsr1_ & 0x20) != 0) && ((trcsr1_ & 0x04) != 0);
    if (sciRxIrq || sciTxIrq) {
        serviceInterrupt(0xFFF0);
        return true;
    }
    return false;
}

void HD63B03Y::setNZ8(uint8_t v) {
    ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z));
    if (v == 0) ccr_ |= FLAG_Z;
    if (v & 0x80) ccr_ |= FLAG_N;
}

void HD63B03Y::setNZ16(uint16_t v) {
    ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z));
    if (v == 0) ccr_ |= FLAG_Z;
    if (v & 0x8000) ccr_ |= FLAG_N;
}

uint8_t HD63B03Y::add8(uint8_t lhs, uint8_t rhs, uint8_t carry) {
    uint16_t res = static_cast<uint16_t>(lhs) + rhs + carry;
    uint8_t r8 = static_cast<uint8_t>(res & 0xFF);
    ccr_ &= static_cast<uint8_t>(~(FLAG_H | FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
    if (((lhs & 0x0F) + (rhs & 0x0F) + carry) > 0x0F) ccr_ |= FLAG_H;
    if (r8 == 0) ccr_ |= FLAG_Z;
    if (r8 & 0x80) ccr_ |= FLAG_N;
    if (((~(lhs ^ rhs)) & (lhs ^ r8)) & 0x80) ccr_ |= FLAG_V;
    if (res > 0xFF) ccr_ |= FLAG_C;
    return r8;
}

uint8_t HD63B03Y::sub8(uint8_t lhs, uint8_t rhs, uint8_t borrow) {
    uint16_t res = static_cast<uint16_t>(lhs) - rhs - borrow;
    uint8_t r8 = static_cast<uint8_t>(res & 0xFF);
    ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
    if (r8 == 0) ccr_ |= FLAG_Z;
    if (r8 & 0x80) ccr_ |= FLAG_N;
    if (((lhs ^ rhs) & (lhs ^ r8)) & 0x80) ccr_ |= FLAG_V;
    if (res & 0x100) ccr_ |= FLAG_C;
    return r8;
}

uint16_t HD63B03Y::add16(uint16_t lhs, uint16_t rhs) {
    uint32_t res = static_cast<uint32_t>(lhs) + rhs;
    uint16_t r16 = static_cast<uint16_t>(res & 0xFFFF);
    ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
    if (r16 == 0) ccr_ |= FLAG_Z;
    if (r16 & 0x8000) ccr_ |= FLAG_N;
    if (((~(lhs ^ rhs)) & (lhs ^ r16)) & 0x8000) ccr_ |= FLAG_V;
    if (res > 0xFFFF) ccr_ |= FLAG_C;
    return r16;
}

uint16_t HD63B03Y::sub16(uint16_t lhs, uint16_t rhs) {
    uint32_t res = static_cast<uint32_t>(lhs) - rhs;
    uint16_t r16 = static_cast<uint16_t>(res & 0xFFFF);
    ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
    if (r16 == 0) ccr_ |= FLAG_Z;
    if (r16 & 0x8000) ccr_ |= FLAG_N;
    if (((lhs ^ rhs) & (lhs ^ r16)) & 0x8000) ccr_ |= FLAG_V;
    if (res & 0x10000) ccr_ |= FLAG_C;
    return r16;
}

void HD63B03Y::cmp16(uint16_t lhs, uint16_t rhs) {
    (void)sub16(lhs, rhs);
}

uint64_t HD63B03Y::runCycles(uint64_t cycles) {
    const uint64_t start = totalCycles_;
    const uint64_t target = start + cycles;
    while (totalCycles_ < target) {
        step();
    }
    return totalCycles_ - start;
}

uint32_t HD63B03Y::step() {
    if (checkInterrupts()) {
        advanceTimersAndSci(10);
        return 10;
    }

    if (sleeping_ || waiting_) {
        advanceTimersAndSci(4);
        return 4;
    }

    uint16_t opPc = pc_;
    uint8_t op = readByte(pc_++);
    uint32_t cyc = 2;

    auto fetch8 = [&]() -> uint8_t { return readByte(pc_++); };
    auto fetch16 = [&]() -> uint16_t {
        uint8_t hi = readByte(pc_++);
        uint8_t lo = readByte(pc_++);
        return static_cast<uint16_t>((hi << 8) | lo);
    };
    auto eaDir = [&]() -> uint16_t { return fetch8(); };
    auto eaIdx = [&]() -> uint16_t { return static_cast<uint16_t>(x_ + fetch8()); };
    auto eaExt = [&]() -> uint16_t { return fetch16(); };

    auto branch = [&](bool cond) {
        int8_t rel = static_cast<int8_t>(fetch8());
        if (cond) pc_ = static_cast<uint16_t>(pc_ + rel);
        cyc = 3;
    };

    auto doNeg = [&](uint8_t v) -> uint8_t {
        uint8_t r = static_cast<uint8_t>(0 - v);
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
        if (r == 0) ccr_ |= FLAG_Z;
        if (r & 0x80) ccr_ |= FLAG_N;
        if (r == 0x80) ccr_ |= FLAG_V;
        if (r != 0) ccr_ |= FLAG_C;
        return r;
    };
    auto doCom = [&](uint8_t v) -> uint8_t {
        uint8_t r = static_cast<uint8_t>(~v);
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V));
        ccr_ |= FLAG_C;
        if (r == 0) ccr_ |= FLAG_Z;
        if (r & 0x80) ccr_ |= FLAG_N;
        return r;
    };
    auto doLsr = [&](uint8_t v) -> uint8_t {
        uint8_t c = v & 0x01;
        uint8_t r = static_cast<uint8_t>(v >> 1);
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
        if (r == 0) ccr_ |= FLAG_Z;
        if (c) ccr_ |= (FLAG_C | FLAG_V); // N=0, so V = N^C = C
        return r;
    };
    auto doRor = [&](uint8_t v) -> uint8_t {
        uint8_t oldC = (ccr_ & FLAG_C) ? 0x80 : 0x00;
        uint8_t newC = v & 0x01;
        uint8_t r = static_cast<uint8_t>((v >> 1) | oldC);
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
        if (r == 0) ccr_ |= FLAG_Z;
        if (r & 0x80) ccr_ |= FLAG_N;
        if (newC) ccr_ |= FLAG_C;
        if (((r >> 7) ^ newC) & 1) ccr_ |= FLAG_V;
        return r;
    };
    auto doAsr = [&](uint8_t v) -> uint8_t {
        uint8_t newC = v & 0x01;
        uint8_t r = static_cast<uint8_t>((v >> 1) | (v & 0x80));
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
        if (r == 0) ccr_ |= FLAG_Z;
        if (r & 0x80) ccr_ |= FLAG_N;
        if (newC) ccr_ |= FLAG_C;
        if (((r >> 7) ^ newC) & 1) ccr_ |= FLAG_V;
        return r;
    };
    auto doAsl = [&](uint8_t v) -> uint8_t {
        uint8_t newC = (v >> 7) & 0x01;
        uint8_t r = static_cast<uint8_t>(v << 1);
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
        if (r == 0) ccr_ |= FLAG_Z;
        if (r & 0x80) ccr_ |= FLAG_N;
        if (newC) ccr_ |= FLAG_C;
        if (((r >> 7) ^ newC) & 1) ccr_ |= FLAG_V;
        return r;
    };
    auto doRol = [&](uint8_t v) -> uint8_t {
        uint8_t oldC = (ccr_ & FLAG_C) ? 1 : 0;
        uint8_t newC = (v >> 7) & 0x01;
        uint8_t r = static_cast<uint8_t>((v << 1) | oldC);
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
        if (r == 0) ccr_ |= FLAG_Z;
        if (r & 0x80) ccr_ |= FLAG_N;
        if (newC) ccr_ |= FLAG_C;
        if (((r >> 7) ^ newC) & 1) ccr_ |= FLAG_V;
        return r;
    };
    auto doDec = [&](uint8_t v) -> uint8_t {
        uint8_t r = static_cast<uint8_t>(v - 1);
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V));
        if (r == 0) ccr_ |= FLAG_Z;
        if (r & 0x80) ccr_ |= FLAG_N;
        if (r == 0x7F) ccr_ |= FLAG_V;
        return r;
    };
    auto doInc = [&](uint8_t v) -> uint8_t {
        uint8_t r = static_cast<uint8_t>(v + 1);
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V));
        if (r == 0) ccr_ |= FLAG_Z;
        if (r & 0x80) ccr_ |= FLAG_N;
        if (r == 0x80) ccr_ |= FLAG_V;
        return r;
    };
    auto doTst = [&](uint8_t v) {
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
        if (v == 0) ccr_ |= FLAG_Z;
        if (v & 0x80) ccr_ |= FLAG_N;
    };
    auto doClr = [&]() -> uint8_t {
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_V | FLAG_C));
        ccr_ |= FLAG_Z;
        return 0;
    };
    auto doLogic = [&](uint8_t r) -> uint8_t {
        ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V));
        if (r == 0) ccr_ |= FLAG_Z;
        if (r & 0x80) ccr_ |= FLAG_N;
        return r;
    };

    switch (op) {
        case 0x01: cyc = 1; break; // NOP
        case 0x04: { // LSRD
            uint16_t d = D();
            uint8_t newC = d & 1;
            d >>= 1;
            a_ = static_cast<uint8_t>(d >> 8);
            b_ = static_cast<uint8_t>(d & 0xFF);
            ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
            if (d == 0) ccr_ |= FLAG_Z;
            if (newC) ccr_ |= (FLAG_C | FLAG_V);
            cyc = 1;
            break;
        }
        case 0x05: { // ASLD
            uint16_t d = D();
            uint8_t newC = (d >> 15) & 1;
            d <<= 1;
            a_ = static_cast<uint8_t>(d >> 8);
            b_ = static_cast<uint8_t>(d & 0xFF);
            ccr_ &= static_cast<uint8_t>(~(FLAG_N | FLAG_Z | FLAG_V | FLAG_C));
            if (d == 0) ccr_ |= FLAG_Z;
            if (d & 0x8000) ccr_ |= FLAG_N;
            if (newC) ccr_ |= FLAG_C;
            if (((d >> 15) ^ newC) & 1) ccr_ |= FLAG_V;
            cyc = 1;
            break;
        }
        case 0x06: ccr_ = static_cast<uint8_t>(a_ | FLAG_FIXED); cyc = 1; break; // TAP
        case 0x07: a_ = static_cast<uint8_t>(ccr_ | FLAG_FIXED); cyc = 1; break; // TPA
        case 0x08: ++x_; if (x_ == 0) ccr_ |= FLAG_Z; else ccr_ &= static_cast<uint8_t>(~FLAG_Z); cyc = 1; break; // INX
        case 0x09: --x_; if (x_ == 0) ccr_ |= FLAG_Z; else ccr_ &= static_cast<uint8_t>(~FLAG_Z); cyc = 1; break; // DEX
        case 0x0A: ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 1; break; // CLV
        case 0x0B: ccr_ |= FLAG_V; cyc = 1; break; // SEV
        case 0x0C: ccr_ &= static_cast<uint8_t>(~FLAG_C); cyc = 1; break; // CLC
        case 0x0D: ccr_ |= FLAG_C; cyc = 1; break; // SEC
        case 0x0E: ccr_ &= static_cast<uint8_t>(~FLAG_I); cyc = 1; break; // CLI
        case 0x0F: ccr_ |= FLAG_I; cyc = 1; break; // SEI
        case 0x10: a_ = sub8(a_, b_, 0); cyc = 1; break; // SBA
        case 0x11: (void)sub8(a_, b_, 0); cyc = 1; break; // CBA
        case 0x16: b_ = doLogic(a_); cyc = 1; break; // TAB
        case 0x17: a_ = doLogic(b_); cyc = 1; break; // TBA
        case 0x18: { // XGDX
            uint16_t d = D();
            a_ = static_cast<uint8_t>(x_ >> 8);
            b_ = static_cast<uint8_t>(x_ & 0xFF);
            x_ = d;
            cyc = 2;
            break;
        }
        case 0x19: { // DAA
            uint8_t msn = a_ & 0xF0;
            uint8_t lsn = a_ & 0x0F;
            uint8_t corr = 0;
            if ((ccr_ & FLAG_H) || lsn > 9) corr |= 0x06;
            if ((ccr_ & FLAG_C) || msn > 0x90 || (msn > 0x80 && lsn > 9)) {
                corr |= 0x60;
                ccr_ |= FLAG_C;
            }
            uint16_t r = static_cast<uint16_t>(a_) + corr;
            if (r > 0xFF) ccr_ |= FLAG_C;
            a_ = static_cast<uint8_t>(r & 0xFF);
            setNZ8(a_);
            cyc = 2;
            break;
        }
        case 0x1A: sleeping_ = true; cyc = 4; break; // SLP
        case 0x1B: a_ = add8(a_, b_, 0); cyc = 1; break; // ABA

        // Branches
        case 0x20: branch(true); break;                                                 // BRA
        case 0x21: branch(false); break;                                                // BRN
        case 0x22: branch((ccr_ & (FLAG_C | FLAG_Z)) == 0); break;                      // BHI
        case 0x23: branch((ccr_ & (FLAG_C | FLAG_Z)) != 0); break;                      // BLS
        case 0x24: branch((ccr_ & FLAG_C) == 0); break;                                 // BCC
        case 0x25: branch((ccr_ & FLAG_C) != 0); break;                                 // BCS
        case 0x26: branch((ccr_ & FLAG_Z) == 0); break;                                 // BNE
        case 0x27: branch((ccr_ & FLAG_Z) != 0); break;                                 // BEQ
        case 0x28: branch((ccr_ & FLAG_V) == 0); break;                                 // BVC
        case 0x29: branch((ccr_ & FLAG_V) != 0); break;                                 // BVS
        case 0x2A: branch((ccr_ & FLAG_N) == 0); break;                                 // BPL
        case 0x2B: branch((ccr_ & FLAG_N) != 0); break;                                 // BMI
        case 0x2C: branch((((ccr_ & FLAG_N) != 0) == ((ccr_ & FLAG_V) != 0))); break;   // BGE
        case 0x2D: branch((((ccr_ & FLAG_N) != 0) != ((ccr_ & FLAG_V) != 0))); break;   // BLT
        case 0x2E: branch((ccr_ & FLAG_Z) == 0 && (((ccr_ & FLAG_N) != 0) == ((ccr_ & FLAG_V) != 0))); break; // BGT
        case 0x2F: branch((ccr_ & FLAG_Z) != 0 || (((ccr_ & FLAG_N) != 0) != ((ccr_ & FLAG_V) != 0))); break; // BLE

        // Stack / Index / Misc
        case 0x30: x_ = static_cast<uint16_t>(sp_ + 1); cyc = 1; break; // TSX
        case 0x31: ++sp_; cyc = 1; break; // INS
        case 0x32: a_ = pullByte(); cyc = 3; break; // PULA
        case 0x33: b_ = pullByte(); cyc = 3; break; // PULB
        case 0x34: --sp_; cyc = 1; break; // DES
        case 0x35: sp_ = static_cast<uint16_t>(x_ - 1); cyc = 1; break; // TXS
        case 0x36: pushByte(a_); cyc = 4; break; // PSHA
        case 0x37: pushByte(b_); cyc = 4; break; // PSHB
        case 0x38: x_ = pullWord(); cyc = 4; break; // PULX
        case 0x39: pc_ = pullWord(); cyc = 5; break; // RTS
        case 0x3A: x_ = static_cast<uint16_t>(x_ + b_); cyc = 1; break; // ABX
        case 0x3B: { // RTI
            ccr_ = static_cast<uint8_t>(pullByte() | FLAG_FIXED);
            b_ = pullByte();
            a_ = pullByte();
            x_ = pullWord();
            pc_ = pullWord();
            cyc = 10;
            break;
        }
        case 0x3C: pushWord(x_); cyc = 5; break; // PSHX
        case 0x3D: { // MUL
            uint16_t prod = static_cast<uint16_t>(a_) * static_cast<uint16_t>(b_);
            a_ = static_cast<uint8_t>(prod >> 8);
            b_ = static_cast<uint8_t>(prod & 0xFF);
            if (b_ & 0x80) ccr_ |= FLAG_C; else ccr_ &= static_cast<uint8_t>(~FLAG_C);
            cyc = 7;
            break;
        }
        case 0x3E: { // WAI
            pushWord(pc_);
            pushWord(x_);
            pushByte(a_);
            pushByte(b_);
            pushByte(ccr_);
            waiting_ = true;
            cyc = 9;
            break;
        }
        case 0x3F: serviceInterrupt(0xFFFA); cyc = 12; break; // SWI

        // Accumulator A ops
        case 0x40: a_ = doNeg(a_); cyc = 1; break;
        case 0x43: a_ = doCom(a_); cyc = 1; break;
        case 0x44: a_ = doLsr(a_); cyc = 1; break;
        case 0x46: a_ = doRor(a_); cyc = 1; break;
        case 0x47: a_ = doAsr(a_); cyc = 1; break;
        case 0x48: a_ = doAsl(a_); cyc = 1; break;
        case 0x49: a_ = doRol(a_); cyc = 1; break;
        case 0x4A: a_ = doDec(a_); cyc = 1; break;
        case 0x4C: a_ = doInc(a_); cyc = 1; break;
        case 0x4D: doTst(a_); cyc = 1; break;
        case 0x4F: a_ = doClr(); cyc = 1; break;

        // Accumulator B ops
        case 0x50: b_ = doNeg(b_); cyc = 1; break;
        case 0x53: b_ = doCom(b_); cyc = 1; break;
        case 0x54: b_ = doLsr(b_); cyc = 1; break;
        case 0x56: b_ = doRor(b_); cyc = 1; break;
        case 0x57: b_ = doAsr(b_); cyc = 1; break;
        case 0x58: b_ = doAsl(b_); cyc = 1; break;
        case 0x59: b_ = doRol(b_); cyc = 1; break;
        case 0x5A: b_ = doDec(b_); cyc = 1; break;
        case 0x5C: b_ = doInc(b_); cyc = 1; break;
        case 0x5D: doTst(b_); cyc = 1; break;
        case 0x5F: b_ = doClr(); cyc = 1; break;

        // Indexed single-operand + 6303 bit-manipulation
        case 0x60: { uint16_t ea = eaIdx(); writeByte(ea, doNeg(readByte(ea))); cyc = 6; break; }
        case 0x61: { uint8_t m = fetch8(); uint16_t ea = eaIdx(); writeByte(ea, doLogic(readByte(ea) & m)); cyc = 7; break; } // AIM idx
        case 0x62: { uint8_t m = fetch8(); uint16_t ea = eaIdx(); writeByte(ea, doLogic(readByte(ea) | m)); cyc = 7; break; } // OIM idx
        case 0x63: { uint16_t ea = eaIdx(); writeByte(ea, doCom(readByte(ea))); cyc = 6; break; }
        case 0x64: { uint16_t ea = eaIdx(); writeByte(ea, doLsr(readByte(ea))); cyc = 6; break; }
        case 0x65: { uint8_t m = fetch8(); uint16_t ea = eaIdx(); writeByte(ea, doLogic(readByte(ea) ^ m)); cyc = 7; break; } // EIM idx
        case 0x66: { uint16_t ea = eaIdx(); writeByte(ea, doRor(readByte(ea))); cyc = 6; break; }
        case 0x67: { uint16_t ea = eaIdx(); writeByte(ea, doAsr(readByte(ea))); cyc = 6; break; }
        case 0x68: { uint16_t ea = eaIdx(); writeByte(ea, doAsl(readByte(ea))); cyc = 6; break; }
        case 0x69: { uint16_t ea = eaIdx(); writeByte(ea, doRol(readByte(ea))); cyc = 6; break; }
        case 0x6A: { uint16_t ea = eaIdx(); writeByte(ea, doDec(readByte(ea))); cyc = 6; break; }
        case 0x6B: { uint8_t m = fetch8(); uint16_t ea = eaIdx(); (void)doLogic(readByte(ea) & m); cyc = 5; break; } // TIM idx
        case 0x6C: { uint16_t ea = eaIdx(); writeByte(ea, doInc(readByte(ea))); cyc = 6; break; }
        case 0x6D: { uint16_t ea = eaIdx(); doTst(readByte(ea)); cyc = 4; break; }
        case 0x6E: pc_ = eaIdx(); cyc = 3; break; // JMP idx
        case 0x6F: { uint16_t ea = eaIdx(); writeByte(ea, doClr()); cyc = 5; break; }

        // Extended single-operand + 6303 direct bit-manipulation
        case 0x70: { uint16_t ea = eaExt(); writeByte(ea, doNeg(readByte(ea))); cyc = 6; break; }
        case 0x71: { uint8_t m = fetch8(); uint16_t ea = eaDir(); writeByte(ea, doLogic(readByte(ea) & m)); cyc = 6; break; } // AIM dir
        case 0x72: { uint8_t m = fetch8(); uint16_t ea = eaDir(); writeByte(ea, doLogic(readByte(ea) | m)); cyc = 6; break; } // OIM dir
        case 0x73: { uint16_t ea = eaExt(); writeByte(ea, doCom(readByte(ea))); cyc = 6; break; }
        case 0x74: { uint16_t ea = eaExt(); writeByte(ea, doLsr(readByte(ea))); cyc = 6; break; }
        case 0x75: { uint8_t m = fetch8(); uint16_t ea = eaDir(); writeByte(ea, doLogic(readByte(ea) ^ m)); cyc = 6; break; } // EIM dir
        case 0x76: { uint16_t ea = eaExt(); writeByte(ea, doRor(readByte(ea))); cyc = 6; break; }
        case 0x77: { uint16_t ea = eaExt(); writeByte(ea, doAsr(readByte(ea))); cyc = 6; break; }
        case 0x78: { uint16_t ea = eaExt(); writeByte(ea, doAsl(readByte(ea))); cyc = 6; break; }
        case 0x79: { uint16_t ea = eaExt(); writeByte(ea, doRol(readByte(ea))); cyc = 6; break; }
        case 0x7A: { uint16_t ea = eaExt(); writeByte(ea, doDec(readByte(ea))); cyc = 6; break; }
        case 0x7B: { uint8_t m = fetch8(); uint16_t ea = eaDir(); (void)doLogic(readByte(ea) & m); cyc = 4; break; } // TIM dir
        case 0x7C: { uint16_t ea = eaExt(); writeByte(ea, doInc(readByte(ea))); cyc = 6; break; }
        case 0x7D: { uint16_t ea = eaExt(); doTst(readByte(ea)); cyc = 4; break; }
        case 0x7E: pc_ = eaExt(); cyc = 3; break; // JMP ext
        case 0x7F: { uint16_t ea = eaExt(); writeByte(ea, doClr()); cyc = 5; break; }

        // A Immediate ($80-$8F)
        case 0x80: a_ = sub8(a_, fetch8(), 0); cyc = 2; break;
        case 0x81: (void)sub8(a_, fetch8(), 0); cyc = 2; break;
        case 0x82: a_ = sub8(a_, fetch8(), ccr_ & FLAG_C); cyc = 2; break;
        case 0x83: { uint16_t r = sub16(D(), fetch16()); a_ = r >> 8; b_ = r & 0xFF; cyc = 3; break; } // SUBD imm
        case 0x84: a_ = doLogic(a_ & fetch8()); cyc = 2; break;
        case 0x85: (void)doLogic(a_ & fetch8()); cyc = 2; break;
        case 0x86: a_ = doLogic(fetch8()); cyc = 2; break;
        case 0x88: a_ = doLogic(a_ ^ fetch8()); cyc = 2; break;
        case 0x89: a_ = add8(a_, fetch8(), ccr_ & FLAG_C); cyc = 2; break;
        case 0x8A: a_ = doLogic(a_ | fetch8()); cyc = 2; break;
        case 0x8B: a_ = add8(a_, fetch8(), 0); cyc = 2; break;
        case 0x8C: cmp16(x_, fetch16()); cyc = 3; break; // CPX imm
        case 0x8D: { int8_t rel = static_cast<int8_t>(fetch8()); pushWord(pc_); pc_ = static_cast<uint16_t>(pc_ + rel); cyc = 5; break; } // BSR
        case 0x8E: sp_ = fetch16(); setNZ16(sp_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 3; break; // LDS imm

        // A Direct ($90-$9F)
        case 0x90: a_ = sub8(a_, readByte(eaDir()), 0); cyc = 3; break;
        case 0x91: (void)sub8(a_, readByte(eaDir()), 0); cyc = 3; break;
        case 0x92: a_ = sub8(a_, readByte(eaDir()), ccr_ & FLAG_C); cyc = 3; break;
        case 0x93: { uint16_t r = sub16(D(), readWord(eaDir())); a_ = r >> 8; b_ = r & 0xFF; cyc = 4; break; }
        case 0x94: a_ = doLogic(a_ & readByte(eaDir())); cyc = 3; break;
        case 0x95: (void)doLogic(a_ & readByte(eaDir())); cyc = 3; break;
        case 0x96: a_ = doLogic(readByte(eaDir())); cyc = 3; break;
        case 0x97: writeByte(eaDir(), doLogic(a_)); cyc = 3; break;
        case 0x98: a_ = doLogic(a_ ^ readByte(eaDir())); cyc = 3; break;
        case 0x99: a_ = add8(a_, readByte(eaDir()), ccr_ & FLAG_C); cyc = 3; break;
        case 0x9A: a_ = doLogic(a_ | readByte(eaDir())); cyc = 3; break;
        case 0x9B: a_ = add8(a_, readByte(eaDir()), 0); cyc = 3; break;
        case 0x9C: cmp16(x_, readWord(eaDir())); cyc = 4; break;
        case 0x9D: { uint16_t ea = eaDir(); pushWord(pc_); pc_ = ea; cyc = 5; break; }
        case 0x9E: sp_ = readWord(eaDir()); setNZ16(sp_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 4; break;
        case 0x9F: writeWord(eaDir(), sp_); setNZ16(sp_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 4; break;

        // A Indexed ($A0-$AF)
        case 0xA0: a_ = sub8(a_, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xA1: (void)sub8(a_, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xA2: a_ = sub8(a_, readByte(eaIdx()), ccr_ & FLAG_C); cyc = 4; break;
        case 0xA3: { uint16_t r = sub16(D(), readWord(eaIdx())); a_ = r >> 8; b_ = r & 0xFF; cyc = 5; break; }
        case 0xA4: a_ = doLogic(a_ & readByte(eaIdx())); cyc = 4; break;
        case 0xA5: (void)doLogic(a_ & readByte(eaIdx())); cyc = 4; break;
        case 0xA6: a_ = doLogic(readByte(eaIdx())); cyc = 4; break;
        case 0xA7: writeByte(eaIdx(), doLogic(a_)); cyc = 4; break;
        case 0xA8: a_ = doLogic(a_ ^ readByte(eaIdx())); cyc = 4; break;
        case 0xA9: a_ = add8(a_, readByte(eaIdx()), ccr_ & FLAG_C); cyc = 4; break;
        case 0xAA: a_ = doLogic(a_ | readByte(eaIdx())); cyc = 4; break;
        case 0xAB: a_ = add8(a_, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xAC: cmp16(x_, readWord(eaIdx())); cyc = 5; break;
        case 0xAD: { uint16_t ea = eaIdx(); pushWord(pc_); pc_ = ea; cyc = 5; break; }
        case 0xAE: sp_ = readWord(eaIdx()); setNZ16(sp_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break;
        case 0xAF: writeWord(eaIdx(), sp_); setNZ16(sp_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break;

        // A Extended ($B0-$BF)
        case 0xB0: a_ = sub8(a_, readByte(eaExt()), 0); cyc = 4; break;
        case 0xB1: (void)sub8(a_, readByte(eaExt()), 0); cyc = 4; break;
        case 0xB2: a_ = sub8(a_, readByte(eaExt()), ccr_ & FLAG_C); cyc = 4; break;
        case 0xB3: { uint16_t r = sub16(D(), readWord(eaExt())); a_ = r >> 8; b_ = r & 0xFF; cyc = 5; break; }
        case 0xB4: a_ = doLogic(a_ & readByte(eaExt())); cyc = 4; break;
        case 0xB5: (void)doLogic(a_ & readByte(eaExt())); cyc = 4; break;
        case 0xB6: a_ = doLogic(readByte(eaExt())); cyc = 4; break;
        case 0xB7: writeByte(eaExt(), doLogic(a_)); cyc = 4; break;
        case 0xB8: a_ = doLogic(a_ ^ readByte(eaExt())); cyc = 4; break;
        case 0xB9: a_ = add8(a_, readByte(eaExt()), ccr_ & FLAG_C); cyc = 4; break;
        case 0xBA: a_ = doLogic(a_ | readByte(eaExt())); cyc = 4; break;
        case 0xBB: a_ = add8(a_, readByte(eaExt()), 0); cyc = 4; break;
        case 0xBC: cmp16(x_, readWord(eaExt())); cyc = 5; break;
        case 0xBD: { uint16_t ea = eaExt(); pushWord(pc_); pc_ = ea; cyc = 6; break; }
        case 0xBE: sp_ = readWord(eaExt()); setNZ16(sp_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break;
        case 0xBF: writeWord(eaExt(), sp_); setNZ16(sp_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break;

        // B Immediate ($C0-$CF)
        case 0xC0: b_ = sub8(b_, fetch8(), 0); cyc = 2; break;
        case 0xC1: (void)sub8(b_, fetch8(), 0); cyc = 2; break;
        case 0xC2: b_ = sub8(b_, fetch8(), ccr_ & FLAG_C); cyc = 2; break;
        case 0xC3: { uint16_t r = add16(D(), fetch16()); a_ = r >> 8; b_ = r & 0xFF; cyc = 3; break; } // ADDD imm
        case 0xC4: b_ = doLogic(b_ & fetch8()); cyc = 2; break;
        case 0xC5: (void)doLogic(b_ & fetch8()); cyc = 2; break;
        case 0xC6: b_ = doLogic(fetch8()); cyc = 2; break;
        case 0xC8: b_ = doLogic(b_ ^ fetch8()); cyc = 2; break;
        case 0xC9: b_ = add8(b_, fetch8(), ccr_ & FLAG_C); cyc = 2; break;
        case 0xCA: b_ = doLogic(b_ | fetch8()); cyc = 2; break;
        case 0xCB: b_ = add8(b_, fetch8(), 0); cyc = 2; break;
        case 0xCC: { uint16_t v = fetch16(); a_ = v >> 8; b_ = v & 0xFF; setNZ16(v); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 3; break; } // LDD imm
        case 0xCE: x_ = fetch16(); setNZ16(x_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 3; break; // LDX imm

        // B Direct ($D0-$DF)
        case 0xD0: b_ = sub8(b_, readByte(eaDir()), 0); cyc = 3; break;
        case 0xD1: (void)sub8(b_, readByte(eaDir()), 0); cyc = 3; break;
        case 0xD2: b_ = sub8(b_, readByte(eaDir()), ccr_ & FLAG_C); cyc = 3; break;
        case 0xD3: { uint16_t r = add16(D(), readWord(eaDir())); a_ = r >> 8; b_ = r & 0xFF; cyc = 4; break; }
        case 0xD4: b_ = doLogic(b_ & readByte(eaDir())); cyc = 3; break;
        case 0xD5: (void)doLogic(b_ & readByte(eaDir())); cyc = 3; break;
        case 0xD6: b_ = doLogic(readByte(eaDir())); cyc = 3; break;
        case 0xD7: writeByte(eaDir(), doLogic(b_)); cyc = 3; break;
        case 0xD8: b_ = doLogic(b_ ^ readByte(eaDir())); cyc = 3; break;
        case 0xD9: b_ = add8(b_, readByte(eaDir()), ccr_ & FLAG_C); cyc = 3; break;
        case 0xDA: b_ = doLogic(b_ | readByte(eaDir())); cyc = 3; break;
        case 0xDB: b_ = add8(b_, readByte(eaDir()), 0); cyc = 3; break;
        case 0xDC: { uint16_t v = readWord(eaDir()); a_ = v >> 8; b_ = v & 0xFF; setNZ16(v); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 4; break; }
        case 0xDD: { uint16_t v = D(); writeWord(eaDir(), v); setNZ16(v); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 4; break; }
        case 0xDE: x_ = readWord(eaDir()); setNZ16(x_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 4; break;
        case 0xDF: writeWord(eaDir(), x_); setNZ16(x_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 4; break;

        // B Indexed ($E0-$EF)
        case 0xE0: b_ = sub8(b_, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xE1: (void)sub8(b_, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xE2: b_ = sub8(b_, readByte(eaIdx()), ccr_ & FLAG_C); cyc = 4; break;
        case 0xE3: { uint16_t r = add16(D(), readWord(eaIdx())); a_ = r >> 8; b_ = r & 0xFF; cyc = 5; break; }
        case 0xE4: b_ = doLogic(b_ & readByte(eaIdx())); cyc = 4; break;
        case 0xE5: (void)doLogic(b_ & readByte(eaIdx())); cyc = 4; break;
        case 0xE6: b_ = doLogic(readByte(eaIdx())); cyc = 4; break;
        case 0xE7: writeByte(eaIdx(), doLogic(b_)); cyc = 4; break;
        case 0xE8: b_ = doLogic(b_ ^ readByte(eaIdx())); cyc = 4; break;
        case 0xE9: b_ = add8(b_, readByte(eaIdx()), ccr_ & FLAG_C); cyc = 4; break;
        case 0xEA: b_ = doLogic(b_ | readByte(eaIdx())); cyc = 4; break;
        case 0xEB: b_ = add8(b_, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xEC: { uint16_t v = readWord(eaIdx()); a_ = v >> 8; b_ = v & 0xFF; setNZ16(v); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break; }
        case 0xED: { uint16_t v = D(); writeWord(eaIdx(), v); setNZ16(v); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break; }
        case 0xEE: x_ = readWord(eaIdx()); setNZ16(x_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break;
        case 0xEF: writeWord(eaIdx(), x_); setNZ16(x_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break;

        // B Extended ($F0-$FF)
        case 0xF0: b_ = sub8(b_, readByte(eaExt()), 0); cyc = 4; break;
        case 0xF1: (void)sub8(b_, readByte(eaExt()), 0); cyc = 4; break;
        case 0xF2: b_ = sub8(b_, readByte(eaExt()), ccr_ & FLAG_C); cyc = 4; break;
        case 0xF3: { uint16_t r = add16(D(), readWord(eaExt())); a_ = r >> 8; b_ = r & 0xFF; cyc = 5; break; }
        case 0xF4: b_ = doLogic(b_ & readByte(eaExt())); cyc = 4; break;
        case 0xF5: (void)doLogic(b_ & readByte(eaExt())); cyc = 4; break;
        case 0xF6: b_ = doLogic(readByte(eaExt())); cyc = 4; break;
        case 0xF7: writeByte(eaExt(), doLogic(b_)); cyc = 4; break;
        case 0xF8: b_ = doLogic(b_ ^ readByte(eaExt())); cyc = 4; break;
        case 0xF9: b_ = add8(b_, readByte(eaExt()), ccr_ & FLAG_C); cyc = 4; break;
        case 0xFA: b_ = doLogic(b_ | readByte(eaExt())); cyc = 4; break;
        case 0xFB: b_ = add8(b_, readByte(eaExt()), 0); cyc = 4; break;
        case 0xFC: { uint16_t v = readWord(eaExt()); a_ = v >> 8; b_ = v & 0xFF; setNZ16(v); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break; }
        case 0xFD: { uint16_t v = D(); writeWord(eaExt(), v); setNZ16(v); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break; }
        case 0xFE: x_ = readWord(eaExt()); setNZ16(x_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break;
        case 0xFF: writeWord(eaExt(), x_); setNZ16(x_); ccr_ &= static_cast<uint8_t>(~FLAG_V); cyc = 5; break;

        default: {
            // HD6303Y Illegal Opcode -> TRAP interrupt ($FFEE)
            pc_ = opPc;
            trapped_ = true;
            serviceInterrupt(0xFFEE);
            cyc = 12;
            break;
        }
    }

    advanceTimersAndSci(cyc);
    return cyc;
}

} // namespace tx802
