// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <vector>

using u8 = uint8_t;
using u32 = uint32_t;
using boolean = bool;
#define TRUE true
#define FALSE false
#define BIT(n) (1u << (n))
#define LOGWARN(...) ((void) 0)

static u32 parity32 (u32 nValue)
{
	return (u32) (__builtin_parity (nValue) & 1);
}

#include "swd_defs.inc"

// Simulated ADIv5 SWD-DP wire with ORUNDETECT enabled.
// Enforces the exact bit-level framing including the mandatory 33-bit data phase
// on WAIT/FAULT responses and STICKYORUN locking until DP_ABORT.ORUNERRCLR.
class CSWDLoader
{
public:
	boolean WriteData (u8 nRequest, u32 nData);
	boolean ReadData (u8 nRequest, u32 *pData);
	void ClearOverrun (void);

	enum TPhase
	{
		PhaseHeader,
		PhaseParkTurn,
		PhaseAck,
		PhaseWriteTurn,
		PhaseWriteData,
		PhaseWriteParity,
		PhaseReadData,
		PhaseReadParity,
		PhaseReadTurn
	};

	struct TSim
	{
		TPhase Phase = PhaseHeader;
		u8 CurrentReq = 0;
		bool IsRead = false;
		u32 LastAck = DP_OK;
		u32 PendingData = 0;
		u32 WrittenData = 0;
		u32 ReadValue = 0x12345678u;
		bool CorruptReadParity = false;
		bool AbortReturnsWait = false;
		bool StickyOrun = false;
		std::vector<u32> ScriptedAcks;
		size_t AckIndex = 0;
		unsigned AbortsCleared = 0;
		unsigned EndTransactions = 0;
		unsigned OkTransactions = 0;
	} m_Sim;

	void Reset (std::vector<u32> Acks, u32 nReadValue = 0x12345678u,
		    bool bCorruptParity = false, bool bAbortReturnsWait = false)
	{
		m_Sim = TSim {};
		m_Sim.ScriptedAcks = std::move (Acks);
		m_Sim.ReadValue = nReadValue;
		m_Sim.CorruptReadParity = bCorruptParity;
		m_Sim.AbortReturnsWait = bAbortReturnsWait;
	}

private:
	void EndTransaction (void)
	{
		++m_Sim.EndTransactions;
	}

	void WriteBits (u32 nBits, unsigned nBitCount)
	{
		if (m_Sim.Phase == PhaseHeader)
		{
			assert (nBitCount == 7);
			// Verify host sends valid request header, never stray data bits.
			assert ((nBits & 1u) == 1u);
			m_Sim.CurrentReq = (u8) (nBits | 0x80u);
			m_Sim.IsRead = (nBits & (1u << 2)) != 0;
			m_Sim.Phase = PhaseParkTurn;
			return;
		}

		if (m_Sim.Phase == PhaseWriteData)
		{
			assert (nBitCount == 32);
			m_Sim.PendingData = nBits;
			m_Sim.Phase = PhaseWriteParity;
			return;
		}

		if (m_Sim.Phase == PhaseWriteParity)
		{
			assert (nBitCount == 1);
			if (m_Sim.LastAck == DP_OK)
			{
				assert (nBits == parity32 (m_Sim.PendingData));
				if (m_Sim.CurrentReq == WR_DP_ABORT)
				{
					if (m_Sim.PendingData & DP_ABORT_ORUNERRCLR)
					{
						m_Sim.StickyOrun = false;
						++m_Sim.AbortsCleared;
					}
				}
				else
				{
					m_Sim.WrittenData = m_Sim.PendingData;
					++m_Sim.OkTransactions;
				}
			}
			m_Sim.Phase = PhaseHeader;
			return;
		}

		assert (false && "Unexpected WriteBits phase");
	}

	u32 ReadBits (unsigned nBitCount)
	{
		if (m_Sim.Phase == PhaseParkTurn)
		{
			assert (nBitCount == 1 + TURN_CYCLES);
			m_Sim.Phase = PhaseAck;
			return 0;
		}

		if (m_Sim.Phase == PhaseAck)
		{
			assert (nBitCount == 3);
			u32 nAck = DP_OK;
			if (m_Sim.CurrentReq == WR_DP_ABORT)
			{
				nAck = m_Sim.AbortReturnsWait ? DP_WAIT : DP_OK;
			}
			else if (m_Sim.StickyOrun)
			{
				nAck = DP_FAULT;
			}
			else if (m_Sim.AckIndex < m_Sim.ScriptedAcks.size ())
			{
				nAck = m_Sim.ScriptedAcks[m_Sim.AckIndex++];
			}

			m_Sim.LastAck = nAck;
			if (nAck == DP_WAIT || nAck == DP_FAULT)
			{
				m_Sim.StickyOrun = true;
			}

			if (m_Sim.IsRead)
			{
				m_Sim.Phase = (nAck == DP_OK || nAck == DP_WAIT || nAck == DP_FAULT)
					? PhaseReadData
					: PhaseReadTurn;
			}
			else
			{
				m_Sim.Phase = PhaseWriteTurn;
			}

			return nAck;
		}

		if (m_Sim.Phase == PhaseWriteTurn)
		{
			assert (nBitCount == TURN_CYCLES);
			m_Sim.Phase = (m_Sim.LastAck == DP_OK
				       || m_Sim.LastAck == DP_WAIT
				       || m_Sim.LastAck == DP_FAULT)
				? PhaseWriteData
				: PhaseHeader;
			return 0;
		}

		if (m_Sim.Phase == PhaseReadData)
		{
			assert (nBitCount == 32);
			m_Sim.Phase = PhaseReadParity;
			return m_Sim.LastAck == DP_OK ? m_Sim.ReadValue : 0u;
		}

		if (m_Sim.Phase == PhaseReadParity)
		{
			assert (nBitCount == 1);
			m_Sim.Phase = PhaseReadTurn;
			if (m_Sim.LastAck != DP_OK)
			{
				return 0u;
			}
			u32 nParity = parity32 (m_Sim.ReadValue);
			if (m_Sim.CorruptReadParity)
			{
				nParity ^= 1u;
			}
			else
			{
				++m_Sim.OkTransactions;
			}
			return nParity;
		}

		if (m_Sim.Phase == PhaseReadTurn)
		{
			assert (nBitCount == TURN_CYCLES);
			m_Sim.Phase = PhaseHeader;
			return 0;
		}

		assert (false && "Unexpected ReadBits phase");
		return 0;
	}
};

#include "swd_ops.inc"

int main (void)
{
	CSWDLoader Loader;

	// 1. WriteData retries DP_WAIT, clocks 33-bit data phase, clears STICKYORUN, and succeeds.
	Loader.Reset ({DP_WAIT, DP_WAIT, DP_WAIT, DP_OK});
	assert (Loader.WriteData (WR_AP_DRW, 0xCAFEBABEu));
	assert (Loader.m_Sim.Phase == CSWDLoader::PhaseHeader);
	assert (Loader.m_Sim.AbortsCleared == 3);
	assert (!Loader.m_Sim.StickyOrun);
	assert (Loader.m_Sim.WrittenData == 0xCAFEBABEu);
	assert (Loader.m_Sim.OkTransactions == 1);
	assert (Loader.m_Sim.EndTransactions == 0);

	// 2. ReadData retries DP_WAIT, clocks 33-bit data phase, clears STICKYORUN, and succeeds.
	Loader.Reset ({DP_WAIT, DP_WAIT, DP_WAIT, DP_OK}, 0xDEADBEEFu);
	u32 nValue = 0;
	assert (Loader.ReadData (RD_AP_DRW, &nValue));
	assert (nValue == 0xDEADBEEFu);
	assert (Loader.m_Sim.Phase == CSWDLoader::PhaseHeader);
	assert (Loader.m_Sim.AbortsCleared == 3);
	assert (!Loader.m_Sim.StickyOrun);
	assert (Loader.m_Sim.OkTransactions == 1);
	assert (Loader.m_Sim.EndTransactions == 0);

	// 3. Persistent DP_WAIT stops at SWD_WAIT_RETRIES and calls EndTransaction once.
	Loader.Reset (std::vector<u32> (SWD_WAIT_RETRIES + 2, DP_WAIT));
	assert (!Loader.WriteData (WR_AP_DRW, 0x11223344u));
	assert (Loader.m_Sim.Phase == CSWDLoader::PhaseHeader);
	assert (Loader.m_Sim.AbortsCleared == SWD_WAIT_RETRIES);
	assert (Loader.m_Sim.EndTransactions == 1);

	Loader.Reset (std::vector<u32> (SWD_WAIT_RETRIES + 2, DP_WAIT));
	assert (!Loader.ReadData (RD_AP_DRW, &nValue));
	assert (Loader.m_Sim.Phase == CSWDLoader::PhaseHeader);
	assert (Loader.m_Sim.AbortsCleared == SWD_WAIT_RETRIES);
	assert (Loader.m_Sim.EndTransactions == 1);

	// 4. DP_FAULT completes the 33-bit data phase, does not retry, and ends the transaction.
	Loader.Reset ({DP_FAULT});
	assert (!Loader.WriteData (WR_AP_DRW, 0x55667788u));
	assert (Loader.m_Sim.Phase == CSWDLoader::PhaseHeader);
	assert (Loader.m_Sim.AbortsCleared == 0);
	assert (Loader.m_Sim.EndTransactions == 1);

	Loader.Reset ({DP_FAULT});
	assert (!Loader.ReadData (RD_AP_DRW, &nValue));
	assert (Loader.m_Sim.Phase == CSWDLoader::PhaseHeader);
	assert (Loader.m_Sim.AbortsCleared == 0);
	assert (Loader.m_Sim.EndTransactions == 1);

	// 5. ReadData parity error fails cleanly and calls EndTransaction once.
	Loader.Reset ({DP_OK}, 0xA5A55A5Au, true);
	assert (!Loader.ReadData (RD_AP_DRW, &nValue));
	assert (Loader.m_Sim.Phase == CSWDLoader::PhaseHeader);
	assert (Loader.m_Sim.EndTransactions == 1);

	// 6. WR_DP_ABORT returning DP_WAIT does not recurse and ends cleanly.
	Loader.Reset ({}, 0, false, true);
	assert (!Loader.WriteData (WR_DP_ABORT, DP_ABORT_ORUNERRCLR));
	assert (Loader.m_Sim.Phase == CSWDLoader::PhaseHeader);
	assert (Loader.m_Sim.AbortsCleared == 0);
	assert (Loader.m_Sim.EndTransactions == 1);

	puts ("PASS CSWDLoader ADIv5 ORUNDETECT data phase, STICKYORUN clear and DP_WAIT retries");
	return 0;
}
