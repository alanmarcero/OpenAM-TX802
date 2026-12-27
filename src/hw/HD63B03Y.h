#pragma once

#include <array>
#include <cstdint>
#include <functional>

namespace tx802 {

// Cycle-accurate Hitachi HD63B03Y microcontroller emulator (2.0 MHz E-clock).
// Supports the complete 6303/63B03Y instruction set including AIM/OIM/EIM/TIM,
// XGDX, ABX, MUL, SLP, LSRD/ASLD, 256-byte internal RAM ($0040-$013F),
// Timer 1 (FRC, OCR1, OCF1, TOF), SCI UART ($10-$13), and Ports 1-6 ($00-$27).
class HD63B03Y {
public:
    using ReadBusFn = std::function<uint8_t(uint16_t addr)>;
    using WriteBusFn = std::function<void(uint16_t addr, uint8_t val)>;
    using PortWriteFn = std::function<void(uint8_t reg, uint8_t val)>;
    using PortReadFn = std::function<uint8_t(uint8_t reg)>;
    using SciTxFn = std::function<void(uint8_t byte)>;

    // CCR bit masks: 1 1 H I N Z V C
    static constexpr uint8_t FLAG_C = 0x01;
    static constexpr uint8_t FLAG_V = 0x02;
    static constexpr uint8_t FLAG_Z = 0x04;
    static constexpr uint8_t FLAG_N = 0x08;
    static constexpr uint8_t FLAG_I = 0x10;
    static constexpr uint8_t FLAG_H = 0x20;
    static constexpr uint8_t FLAG_FIXED = 0xC0;

    HD63B03Y();

    void setBusCallbacks(ReadBusFn r, WriteBusFn w);
    void setFastMemory(const uint8_t* rom8000, uint8_t* sram2000,
                       const uint8_t* bank6000Read = nullptr,
                       uint8_t* bank6000Write = nullptr) noexcept;
    void setPortCallbacks(PortReadFn pr, PortWriteFn pw);
    void setSciTxCallback(SciTxFn tx);

    void reset();
    uint32_t step();                    // Execute 1 instruction, return E-clock cycles elapsed
    uint64_t runCycles(uint64_t cycles); // Run for at least `cycles` E-clock cycles; returns actual executed

    // Inject incoming MIDI byte into SCI RDR ($12) and raise RDRF
    bool receiveSciByte(uint8_t byte);
    bool isSciRxReady() const { return (trcsr1_ & 0x80) == 0; }

    // Set/clear Port 6 CSR bit 7 (IS3F: Sub-CPU ready/acknowledge flag)
    void setPort6Ack(bool ready);

    // Direct register access for diagnostics/testing
    uint8_t A() const { return a_; }
    uint8_t B() const { return b_; }
    uint16_t D() const { return static_cast<uint16_t>((a_ << 8) | b_); }
    uint16_t X() const { return x_; }
    uint16_t SP() const { return sp_; }
    uint16_t PC() const { return pc_; }
    uint8_t CCR() const { return ccr_; }
    uint64_t totalCycles() const { return totalCycles_; }
    bool trapped() const { return trapped_; }

    uint8_t readInternalRam(uint16_t addr) const {
        return (addr >= 0x0040 && addr <= 0x013F) ? iram_[addr - 0x0040] : 0;
    }

    uint8_t readByte(uint16_t addr);
    void writeByte(uint16_t addr, uint8_t val);

private:
    uint16_t readWord(uint16_t addr);
    void writeWord(uint16_t addr, uint16_t val);

    uint8_t readInternalReg(uint8_t reg);
    void writeInternalReg(uint8_t reg, uint8_t val);

    void pushByte(uint8_t val);
    uint8_t pullByte();
    void pushWord(uint16_t val);
    uint16_t pullWord();

    void serviceInterrupt(uint16_t vector);
    void advanceTimersAndSci(uint32_t cycles);
    bool checkInterrupts();

    // ALU helpers
    void setNZ8(uint8_t v);
    void setNZ16(uint16_t v);
    uint8_t add8(uint8_t a, uint8_t b, uint8_t carry);
    uint8_t sub8(uint8_t a, uint8_t b, uint8_t borrow);
    uint16_t add16(uint16_t a, uint16_t b);
    uint16_t sub16(uint16_t a, uint16_t b);
    void cmp16(uint16_t a, uint16_t b);

    // CPU core registers
    uint8_t a_ = 0;
    uint8_t b_ = 0;
    uint16_t x_ = 0;
    uint16_t sp_ = 0;
    uint16_t pc_ = 0;
    uint8_t ccr_ = FLAG_FIXED | FLAG_I;
    bool sleeping_ = false;
    bool waiting_ = false;
    bool trapped_ = false;
    uint64_t totalCycles_ = 0;

    // 256-byte on-chip RAM ($0040-$013F)
    std::array<uint8_t, 256> iram_{};

    // On-chip I/O registers ($00-$27)
    std::array<uint8_t, 0x28> regs_{};

    // Timer 1 state
    uint16_t frc_ = 0;
    uint16_t ocr1_ = 0xFFFF;
    uint16_t ocr2_ = 0xFFFF;
    uint16_t icr_ = 0;
    uint8_t tcsr1_ = 0;
    uint8_t tcsr2_ = 0;
    uint8_t tcsr3_ = 0;
    bool tcsr1ReadWhileOcf1_ = false;
    bool tcsr1ReadWhileTof_ = false;
    uint8_t frcLowLatch_ = 0;
    uint8_t frcWriteHighLatch_ = 0;

    // SCI state ($10-$13)
    uint8_t rmcr_ = 0;
    uint8_t trcsr1_ = 0x20; // TDRE = 1 initially
    uint8_t rdr_ = 0;
    uint8_t tdr_ = 0;
    bool trcsrReadWhileRdrf_ = false;
    bool trcsrReadWhileTdre_ = false;
    uint32_t sciTxCountdown_ = 0;

    // Port 6 CSR ($21)
    uint8_t p6csr_ = 0x80; // Bit 7 = IS3F (Sub-CPU ACK ready)

    const uint8_t* fastRom8000_ = nullptr;
    uint8_t* fastSram2000_ = nullptr;
    const uint8_t* fastBank6000Read_ = nullptr;
    uint8_t* fastBank6000Write_ = nullptr;
    ReadBusFn readBus_;
    WriteBusFn writeBus_;
    PortReadFn portRead_;
    PortWriteFn portWrite_;
    SciTxFn sciTx_;
};

} // namespace tx802
