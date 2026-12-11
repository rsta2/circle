// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <new>
#include <unordered_map>

using u32 = uint32_t;
using uintptr = uintptr_t;
using boolean = bool;
#define TRUE true
#define FALSE false

enum TDREQ
{
	DREQSourcePCM = 2
};

enum THeapTag
{
	HEAP_DMA30 = 1
};

constexpr unsigned DMA_CHANNEL_LITE = 1U;
constexpr unsigned DMA_CHANNEL_MAX = 14U;
constexpr unsigned ARM_IRQ_DMA0 = 16U;
constexpr u32 TXFR_LEN_MAX_LITE = 0xFFFFU;
constexpr u32 GPU_IO_BASE = 0x7E000000U;

constexpr u32 ARM_DMA_INT_STATUS = 0xFE0U;
constexpr u32 ARM_DMA_ENABLE = 0xFF0U;
constexpr u32 ARM_DMACHAN_CS (unsigned ch) { return 0x100U * ch + 0x00U; }
constexpr u32 ARM_DMACHAN_CONBLK_AD (unsigned ch) { return 0x100U * ch + 0x04U; }

constexpr u32 CS_RESET = 1U << 31;
constexpr u32 CS_WAIT_FOR_OUTSTANDING_WRITES = 1U << 28;
constexpr u32 CS_PANIC_PRIORITY_SHIFT = 20U;
constexpr u32 CS_PRIORITY_SHIFT = 16U;
constexpr u32 CS_INT = 1U << 2;
constexpr u32 CS_ACTIVE = 1U << 0;
constexpr u32 DEFAULT_PANIC_PRIORITY = 15U;
constexpr u32 DEFAULT_PRIORITY = 1U;

constexpr u32 TI_PERMAP_SHIFT = 16U;
constexpr u32 TI_BURST_LENGTH_SHIFT = 12U;
constexpr u32 TI_SRC_WIDTH = 1U << 9;
constexpr u32 TI_SRC_INC = 1U << 8;
constexpr u32 TI_DEST_DREQ = 1U << 6;
constexpr u32 TI_DEST_WIDTH = 1U << 5;
constexpr u32 TI_DEST_INC = 1U << 4;
constexpr u32 TI_SRC_DREQ = 1U << 10;
constexpr u32 TI_WAIT_RESP = 1U << 3;
constexpr u32 TI_INTEN = 1U << 0;
constexpr u32 DEFAULT_BURST_LENGTH = 0U;

struct TDMAControlBlock
{
	u32 nTransferInformation;
	u32 nSourceAddress;
	u32 nDestinationAddress;
	u32 nTransferLength;
	u32 n2DModeStride;
	u32 nNextControlBlockAddress;
	u32 nReserved[2];
};

static u32 BUS_ADDRESS (uintptr addr)
{
	return static_cast<u32> (addr & 0xFFFFFFFFU);
}

// Custom placement new/delete for HEAP_DMA30 that poisons memory with 0xA5
// and supports injecting allocation failures on a specific call count.
static unsigned g_allocCount = 0;
static unsigned g_failOnAlloc = 0;
static int g_liveAllocs = 0;

void *operator new (size_t size, THeapTag) noexcept
{
	++g_allocCount;
	if (g_failOnAlloc != 0 && g_allocCount == g_failOnAlloc)
	{
		return nullptr;
	}
	void *p = malloc (size);
	if (p)
	{
		memset (p, 0xA5, size);
		++g_liveAllocs;
	}
	return p;
}

void *operator new[] (size_t size, THeapTag) noexcept
{
	return operator new (size, HEAP_DMA30);
}

static void PeripheralEntry (void) {}
static void PeripheralExit (void) {}

struct CTimer
{
	static void SimpleusDelay (unsigned) {}
};

static std::unordered_map<uintptr, unsigned> g_cacheCleanCount;

static void CleanAndInvalidateDataCacheRange (uintptr nAddress, size_t)
{
	g_cacheCleanCount[nAddress]++;
}

struct CInterruptSystem
{
	unsigned connectCount = 0;
	unsigned disconnectCount = 0;
	void ConnectIRQ (unsigned, void (*)(void *), void *) { ++connectCount; }
	void DisconnectIRQ (unsigned) { ++disconnectCount; }
};

struct CMachineInfo
{
	unsigned nextChannel = 7;
	unsigned allocCount = 0;
	unsigned freeCount = 0;
	unsigned lastFreed = 999;

	static CMachineInfo *Get (void)
	{
		static CMachineInfo info;
		return &info;
	}

	unsigned AllocateDMAChannel (unsigned)
	{
		++allocCount;
		return nextChannel;
	}

	void FreeDMAChannel (unsigned ch)
	{
		++freeCount;
		lastFreed = ch;
	}
};

static std::unordered_map<u32, u32> g_regs;
static unsigned g_csResetWrites = 0;
static void (*g_onActiveHook) (void) = nullptr;

static u32 read32 (u32 addr)
{
	auto it = g_regs.find (addr);
	return it != g_regs.end () ? it->second : 0U;
}

static void write32 (u32 addr, u32 val)
{
	if ((addr & 0xFFU) == 0x00U && (val & CS_RESET))
	{
		++g_csResetWrites;
		g_regs[addr] = val & ~CS_RESET;
		return;
	}
	g_regs[addr] = val;
	if ((addr & 0xFFU) == 0x00U && (val & CS_ACTIVE) && g_onActiveHook)
	{
		g_onActiveHook ();
	}
}

class CDMASoundBuffers
{
public:
	enum TState
	{
		StateCreated,
		StateIdle,
		StateRunning,
		StateCancelled,
		StateTerminating,
		StateFailed,
		StateUnknown
	};

	typedef unsigned TChunkCompletedHandler (boolean bStatus, u32 *pBuffer,
						 unsigned nChunkSize, void *pParam);

	CDMASoundBuffers (boolean bDirectionOut, u32 nIOAddress, TDREQ DREQ,
			  unsigned nChunkSize, CInterruptSystem *pInterruptSystem,
			  u32 nNullLevel = 0)
	:	m_bDirectionOut {bDirectionOut},
		m_nIOAddress {nIOAddress},
		m_DREQ {DREQ},
		m_nChunkSize {nChunkSize},
		m_pInterruptSystem {pInterruptSystem},
		m_nNullLevel {nNullLevel},
		m_pHandler {0},
		m_pParam {0},
		m_bIRQConnected {FALSE},
		m_State {StateCreated},
		m_nDMAChannel {DMA_CHANNEL_MAX + 1},
		m_pDMABuffer {nullptr, nullptr},
		m_pControlBlock {nullptr, nullptr},
		m_nNextBuffer {0}
	{
	}

	~CDMASoundBuffers (void);
	boolean Prepare (void);
	boolean Start (TChunkCompletedHandler *pHandler, void *pParam = 0);

	// Test accessors
	TState State (void) const { return m_State; }
	void SetIdleForRestart (void) { m_State = StateIdle; }
	TDMAControlBlock *CB (unsigned i) const { return m_pControlBlock[i]; }
	u32 *Buf (unsigned i) const { return m_pDMABuffer[i]; }
	unsigned Channel (void) const { return m_nDMAChannel; }

private:
	boolean GetNextChunk (boolean bFirstCall);
	static void InterruptStub (void *) {}
	boolean SetupDMAControlBlock (unsigned nID);

	boolean m_bDirectionOut;
	u32 m_nIOAddress;
	TDREQ m_DREQ;
	unsigned m_nChunkSize;
	CInterruptSystem *m_pInterruptSystem;
	u32 m_nNullLevel;

	TChunkCompletedHandler *m_pHandler;
	void *m_pParam;

	boolean m_bIRQConnected;
	volatile TState m_State;

	unsigned m_nDMAChannel;
	u32 *m_pDMABuffer[2];
	TDMAControlBlock *m_pControlBlock[2];

	unsigned m_nNextBuffer;
};

#include "dmasoundbuffers_extracted.inc"

struct TTestCtx
{
	CDMASoundBuffers *pBufs = nullptr;
	unsigned chunkSize = 0;
	unsigned callbackCalls = 0;
	unsigned returnWords = 0;
	bool activeHookRan = false;
	u32 cb0LenAtActive = 0;
	u32 cb1LenAtActive = 0;
	u32 cb0NextAtActive = 0;
	unsigned callbacksAtActive = 0;
	CDMASoundBuffers::TState stateAtActive = CDMASoundBuffers::StateUnknown;
};

static TTestCtx *g_ctx = nullptr;

static unsigned TestHandler (boolean bStatus, u32 *pBuffer, unsigned nChunkSize, void *pParam)
{
	assert (bStatus);
	assert (pBuffer != nullptr);
	auto *ctx = static_cast<TTestCtx *> (pParam);
	++ctx->callbackCalls;
	unsigned words = ctx->returnWords <= nChunkSize ? ctx->returnWords : nChunkSize;
	for (unsigned i = 0; i < words; ++i)
	{
		pBuffer[i] = 0x12340000U + i;
	}
	return words;
}

static void OnActiveCheck (void)
{
	assert (g_ctx != nullptr);
	g_ctx->activeHookRan = true;
	g_ctx->callbacksAtActive = g_ctx->callbackCalls;
	g_ctx->cb0LenAtActive = g_ctx->pBufs->CB (0)->nTransferLength;
	g_ctx->cb1LenAtActive = g_ctx->pBufs->CB (1)->nTransferLength;
	g_ctx->cb0NextAtActive = g_ctx->pBufs->CB (0)->nNextControlBlockAddress;
	g_ctx->stateAtActive = g_ctx->pBufs->State ();
}

static void ResetGlobals (void)
{
	g_regs.clear ();
	g_cacheCleanCount.clear ();
	g_allocCount = 0;
	g_failOnAlloc = 0;
	g_csResetWrites = 0;
	g_onActiveHook = nullptr;
	g_ctx = nullptr;
	CMachineInfo::Get ()->allocCount = 0;
	CMachineInfo::Get ()->freeCount = 0;
	CMachineInfo::Get ()->lastFreed = 999;
}

static void TestTxStartPrefillsBuffer1BeforeActive (void)
{
	ResetGlobals ();
	CInterruptSystem intr;
	constexpr unsigned kChunk = 32U;
	constexpr unsigned kFill = 24U;
	CDMASoundBuffers bufs (TRUE, 0x3F203004U, DREQSourcePCM, kChunk, &intr, 0x55AAU);

	// 1) Prepare() initializes nTransferLength on both TX control blocks
	assert (bufs.Prepare ());
	assert (bufs.CB (0)->nTransferLength == kChunk * sizeof (u32));
	assert (bufs.CB (1)->nTransferLength == kChunk * sizeof (u32));

	// 2) Start() fills buffer 0 AND pre-fills buffer 1 BEFORE setting CS_ACTIVE
	TTestCtx ctx;
	ctx.pBufs = &bufs;
	ctx.chunkSize = kChunk;
	ctx.returnWords = kFill;
	g_ctx = &ctx;
	g_onActiveHook = OnActiveCheck;

	assert (bufs.Start (TestHandler, &ctx));
	assert (ctx.activeHookRan);
	assert (ctx.callbacksAtActive == 1U);
	assert (ctx.stateAtActive == CDMASoundBuffers::StateRunning);
	assert (ctx.cb0LenAtActive == kChunk * sizeof (u32));
	assert (ctx.cb1LenAtActive == kFill * sizeof (u32));
	assert (ctx.cb0NextAtActive == BUS_ADDRESS (reinterpret_cast<uintptr> (bufs.CB (1))));
	assert (bufs.Buf (0)[0] == 0x55AAU);
	assert (bufs.Buf (1)[0] == 0x12340000U);

	bufs.SetIdleForRestart ();
}

static void TestTxStartEmptyThenRestart (void)
{
	ResetGlobals ();
	CInterruptSystem intr;
	constexpr unsigned kChunk = 16U;
	CDMASoundBuffers bufs (TRUE, 0x3F203004U, DREQSourcePCM, kChunk, &intr, 0U);

	// First Start(): handler returns 0 chunks -> CB[0] stops chain before CS_ACTIVE
	TTestCtx ctx;
	ctx.pBufs = &bufs;
	ctx.chunkSize = kChunk;
	ctx.returnWords = 0U;
	g_ctx = &ctx;
	g_onActiveHook = OnActiveCheck;

	assert (bufs.Start (TestHandler, &ctx));
	assert (ctx.activeHookRan);
	assert (ctx.callbacksAtActive == 1U);
	assert (ctx.stateAtActive == CDMASoundBuffers::StateTerminating);
	assert (ctx.cb0NextAtActive == 0U);

	// Simulate completion to StateIdle, then restart with data -> CB[0] re-linked to CB[1]
	bufs.SetIdleForRestart ();
	ctx.activeHookRan = false;
	ctx.callbackCalls = 0;
	ctx.returnWords = kChunk;

	assert (bufs.Start (TestHandler, &ctx));
	assert (ctx.activeHookRan);
	assert (ctx.callbacksAtActive == 1U);
	assert (ctx.stateAtActive == CDMASoundBuffers::StateRunning);
	assert (ctx.cb0NextAtActive == BUS_ADDRESS (reinterpret_cast<uintptr> (bufs.CB (1))));
	assert (ctx.cb1LenAtActive == kChunk * sizeof (u32));

	bufs.SetIdleForRestart ();
}

static void TestPrepareFailureFreesChannelAndSkipsReset (void)
{
	ResetGlobals ();
	CInterruptSystem intr;
	g_failOnAlloc = 4U; // Fail on 4th allocation (CB[1])

	{
		CDMASoundBuffers bufs (TRUE, 0x3F203004U, DREQSourcePCM, 16U, &intr);
		assert (!bufs.Prepare ());
		assert (bufs.State () == CDMASoundBuffers::StateFailed);
		assert (CMachineInfo::Get ()->allocCount == 1U);
		assert (CMachineInfo::Get ()->freeCount == 1U);
		assert (CMachineInfo::Get ()->lastFreed == 7U);
		assert (bufs.Channel () == DMA_CHANNEL_MAX + 1);
		assert (bufs.CB (0) == nullptr);
		assert (bufs.CB (1) == nullptr);
		assert (bufs.Buf (0) == nullptr);
		assert (bufs.Buf (1) == nullptr);
	}

	// Destructor must not issue CS_RESET on a channel that was never enabled
	assert (g_csResetWrites == 0U);
	assert (intr.connectCount == 0U);
	assert (intr.disconnectCount == 0U);
}

int main (void)
{
	TestTxStartPrefillsBuffer1BeforeActive ();
	TestTxStartEmptyThenRestart ();
	TestPrepareFailureFreesChannelAndSkipsReset ();
	puts ("PASS CDMASoundBuffers TX start pre-fill, CB length init, and Prepare cleanup");
	return 0;
}
