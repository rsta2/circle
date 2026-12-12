// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <unordered_map>

using u32 = uint32_t;

constexpr unsigned long EMMC_STATUS = 0x24UL;
constexpr unsigned long EMMC_CONTROL1 = 0x2CUL;
constexpr u32 SD_GET_CLOCK_DIVIDER_FAIL = 0xFFFFFFFFU;
constexpr unsigned CLOCKHZ = 1000000U;

enum TLogSeverity
{
	LogError,
	LogWarning,
	LogNotice,
	LogDebug
};

struct CTimer
{
	unsigned ticks = 0;
	unsigned tickStepOnRead = 100000;

	unsigned GetClockTicks (void) const { return ticks; }
};

static CTimer g_timer;
static std::unordered_map<unsigned long, u32> g_regs;
static unsigned g_statusReads = 0;
static unsigned g_clearStatusAfterReads = 0;
static unsigned g_control1Writes = 0;

static u32 read32 (unsigned long reg)
{
	if (reg == EMMC_STATUS)
	{
		++g_statusReads;
		g_timer.ticks += g_timer.tickStepOnRead;
		if (g_clearStatusAfterReads != 0 && g_statusReads >= g_clearStatusAfterReads)
		{
			g_regs[EMMC_STATUS] &= ~3U;
		}
	}
	auto it = g_regs.find (reg);
	return it != g_regs.end () ? it->second : 0U;
}

static void write32 (unsigned long reg, u32 val)
{
	if (reg == EMMC_CONTROL1)
	{
		++g_control1Writes;
	}
	g_regs[reg] = val;
}

class CEMMCDevice
{
public:
	CEMMCDevice (u32 hci_ver = 2U)
	:	m_pTimer (&g_timer),
		m_hci_ver (hci_ver)
	{
	}

	u32 GetClockDivider (u32 base_clock, u32 target_rate);
	int SwitchClockRate (u32 base_clock, u32 target_rate);
	int TimeoutWait (unsigned long reg, unsigned mask, int value, unsigned usec);

private:
	void usDelay (unsigned usec) { g_timer.ticks += usec; }
	void LogWrite (TLogSeverity, const char *, ...) {}

	CTimer *m_pTimer;
	u32 m_hci_ver;
};

#include "emmc_extracted.inc"

static u32 DecodeDenominator (u32 regval)
{
	u32 freq_select = (regval >> 8) & 0xFFU;
	u32 upper_bits = (regval >> 6) & 0x3U;
	u32 divisor = freq_select | (upper_bits << 8);
	return divisor == 0U ? 1U : divisor * 2U;
}

static void TestClockDivider (void)
{
	CEMMCDevice dev (2U);

	// Exact multiples
	assert (DecodeDenominator (dev.GetClockDivider (100000000U, 25000000U)) == 4U);
	assert (DecodeDenominator (dev.GetClockDivider (50000000U, 50000000U)) == 1U);
	assert (DecodeDenominator (dev.GetClockDivider (25000000U, 50000000U)) == 1U);
	assert (DecodeDenominator (dev.GetClockDivider (250000000U, 50000000U)) == 8U);

	// Non-exact ratios where targetted_divisor-- previously overclocked the card
	struct TCase
	{
		u32 base;
		u32 target;
		u32 expectedDenom;
	};
	const TCase cases[] =
	{
		{ 125000000U, 50000000U, 4U },	// 31.25 MHz <= 50 MHz (old bug: denom 1 -> 125 MHz!)
		{  51000000U, 25000000U, 4U },	// 12.75 MHz <= 25 MHz (old bug: denom 1 -> 51 MHz!)
		{ 101000000U, 25000000U, 8U },	// 12.625 MHz <= 25 MHz (old bug: denom 4 -> 25.25 MHz!)
		{  45000000U, 25000000U, 2U },	// 22.5 MHz <= 25 MHz (old bug: underflow -> denom 2046!)
		{  60000000U, 50000000U, 2U },	// 30 MHz <= 50 MHz (old bug: underflow -> denom 2046!)
		{ 100000100U,   400000U, 256U },	// 390.6 kHz <= 400 kHz SD_CLOCK_ID limit
		{ 102400100U,   400000U, 512U }		// 200.0 kHz <= 400 kHz (old bug: denom 256 -> >400 kHz!)
	};

	for (const auto &c : cases)
	{
		u32 regval = dev.GetClockDivider (c.base, c.target);
		assert (regval != SD_GET_CLOCK_DIVIDER_FAIL);
		u32 denom = DecodeDenominator (regval);
		assert (denom == c.expectedDenom);
		assert (c.base / denom <= c.target);
	}

	// Unsupported HCI version
	CEMMCDevice oldDev (1U);
	assert (oldDev.GetClockDivider (100000000U, 25000000U) == SD_GET_CLOCK_DIVIDER_FAIL);
}

static void TestSwitchClockRateTimeout (void)
{
	CEMMCDevice dev (2U);

	// 1) Stuck CMD inhibit bit -> must time out and return -1 without touching EMMC_CONTROL1
	g_regs.clear ();
	g_timer.ticks = 0;
	g_timer.tickStepOnRead = 100000;
	g_statusReads = 0;
	g_clearStatusAfterReads = 0;
	g_control1Writes = 0;
	g_regs[EMMC_STATUS] = 1U;
	g_regs[EMMC_CONTROL1] = 0x000E0007U;

	assert (dev.SwitchClockRate (100000000U, 25000000U) == -1);
	assert (g_control1Writes == 0U);
	assert (g_regs[EMMC_CONTROL1] == 0x000E0007U);

	// 2) Stuck DAT inhibit bit -> must also time out and return -1
	g_timer.ticks = 0;
	g_statusReads = 0;
	g_regs[EMMC_STATUS] = 2U;
	assert (dev.SwitchClockRate (100000000U, 25000000U) == -1);
	assert (g_control1Writes == 0U);

	// 3) Inhibit bits clear after 3 polls -> succeeds and programs divider + re-enables clock
	g_timer.ticks = 0;
	g_statusReads = 0;
	g_clearStatusAfterReads = 3;
	g_regs[EMMC_STATUS] = 3U;
	g_regs[EMMC_CONTROL1] = 0x000E0007U;

	assert (dev.SwitchClockRate (125000000U, 50000000U) == 0);
	assert (g_control1Writes == 3U);
	assert ((g_regs[EMMC_CONTROL1] & (1U << 2)) != 0U);
	assert (DecodeDenominator (g_regs[EMMC_CONTROL1] & 0xFFE0U) == 4U);
}

int main (void)
{
	TestClockDivider ();
	TestSwitchClockRateTimeout ();
	puts ("PASS CEMMCDevice GetClockDivider ceiling division and SwitchClockRate timeout");
	return 0;
}
