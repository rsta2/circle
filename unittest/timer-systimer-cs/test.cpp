// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <vector>

using u32 = uint32_t;

constexpr u32 ARM_SYSTIMER_CS = 0x00U;
constexpr u32 ARM_SYSTIMER_CLO = 0x04U;
constexpr u32 ARM_SYSTIMER_C3 = 0x18U;
constexpr u32 CLOCKHZ = 1000000U;
constexpr u32 HZ = 100U;
constexpr u32 TICK_US = CLOCKHZ / HZ;

static void PeripheralEntry (void) {}
static void PeripheralExit (void) {}

struct CSpinLock
{
	void Acquire (void) {}
	void Release (void) {}
};

// Mock BCM283x System Timer hardware state.
static u32 g_cs = 0;
static u32 g_clo = 0;
static u32 g_c3 = 0;
static bool g_stallOnFinalC3Write = false;
static bool g_latchSpuriousOnFirstC3 = false;
static unsigned g_c3Writes = 0;

struct TWriteOp
{
	u32 reg;
	u32 val;
};
static std::vector<TWriteOp> g_writes;

static u32 read32 (u32 reg)
{
	if (reg == ARM_SYSTIMER_CS)
	{
		return g_cs;
	}
	if (reg == ARM_SYSTIMER_CLO)
	{
		u32 val = g_clo;
		// Simulate a bus stall or FIQ advancing CLO to match C3 right after
		// the final C3 write and while checking CLO, before the handler exits.
		if (g_stallOnFinalC3Write && (int) (g_c3 - g_clo) >= 2)
		{
			g_clo = g_c3;
			g_cs |= (1U << 3);
		}
		return val;
	}
	if (reg == ARM_SYSTIMER_C3)
	{
		return g_c3;
	}
	assert (false && "unexpected register read");
	return 0U;
}

static void write32 (u32 reg, u32 val)
{
	g_writes.push_back ({reg, val});
	if (reg == ARM_SYSTIMER_CS)
	{
		// Write-1-to-clear match bits
		g_cs &= ~val;
		return;
	}
	if (reg == ARM_SYSTIMER_C3)
	{
		++g_c3Writes;
		g_c3 = val;
		if (g_latchSpuriousOnFirstC3 && g_c3Writes == 1U)
		{
			g_cs |= (1U << 3);
		}
		return;
	}
	assert (false && "unexpected register write");
}

class CTimer
{
public:
	typedef void TPeriodicHandler (void);

	CTimer (void)
	:	m_nTicks (0),
		m_nUptime (0),
		m_nTime (0),
		m_nPeriodicHandlers (0)
	{
	}

	void InterruptHandler (void);

	unsigned Ticks (void) const { return m_nTicks; }

private:
	void PollKernelTimers (void) {}

	volatile unsigned m_nTicks;
	volatile unsigned m_nUptime;
	volatile unsigned m_nTime;
	CSpinLock m_TimeSpinLock;
	TPeriodicHandler *m_pPeriodicHandler[4] = {};
	unsigned m_nPeriodicHandlers;
};

#include "timer_extracted.inc"

static void ResetMock (u32 clo, u32 c3, u32 cs = (1U << 3))
{
	g_clo = clo;
	g_c3 = c3;
	g_cs = cs;
	g_stallOnFinalC3Write = false;
	g_latchSpuriousOnFirstC3 = false;
	g_c3Writes = 0;
	g_writes.clear ();
}

static void TestNormalTickClearsCSBeforeC3 (void)
{
	ResetMock (10005U, 10000U);
	CTimer timer;
	timer.InterruptHandler ();

	assert (timer.Ticks () == 1U);
	assert (g_c3 == 20000U);
	assert ((g_cs & (1U << 3)) == 0U);
	assert (g_writes.size () == 2U);
	assert (g_writes[0].reg == ARM_SYSTIMER_CS && g_writes[0].val == (1U << 3));
	assert (g_writes[1].reg == ARM_SYSTIMER_C3 && g_writes[1].val == 20000U);
}

static void TestNextMatchAfterFinalC3WriteIsNotLost (void)
{
	ResetMock (10005U, 10000U);
	g_stallOnFinalC3Write = true;
	CTimer timer;
	timer.InterruptHandler ();

	// Hardware latched CS.M3 for the new compare value (20000) after C3 was
	// written. Clearing CS before C3 guarantees this match is preserved.
	assert (g_c3 == 20000U);
	assert ((g_cs & (1U << 3)) != 0U);
}

static void TestCatchupClearsSpuriousIntermediateMatch (void)
{
	// C3 is 2.5 ticks behind CLO; first iteration latches a spurious M3 match.
	ResetMock (35000U, 10000U);
	g_latchSpuriousOnFirstC3 = true;
	CTimer timer;
	timer.InterruptHandler ();

	assert (g_c3 == 40000U);
	assert ((int) (g_c3 - g_clo) >= 2);
	assert ((g_cs & (1U << 3)) == 0U);
	assert (g_c3Writes == 3U);
}

static void TestWraparound32Bit (void)
{
	ResetMock (0xFFFFF005U, 0xFFFFF000U);
	CTimer timer;
	timer.InterruptHandler ();

	assert (g_c3 == static_cast<u32> (0xFFFFF000U + TICK_US));
	assert ((int) (g_c3 - g_clo) >= 2);
	assert ((g_cs & (1U << 3)) == 0U);
}

int main (void)
{
	TestNormalTickClearsCSBeforeC3 ();
	TestNextMatchAfterFinalC3WriteIsNotLost ();
	TestCatchupClearsSpuriousIntermediateMatch ();
	TestWraparound32Bit ();
	puts ("PASS CTimer ARM_SYSTIMER_CS clear ordering before ARM_SYSTIMER_C3");
	return 0;
}
