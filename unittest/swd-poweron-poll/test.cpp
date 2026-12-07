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

#include "swd_defs.inc"

class CSWDLoader
{
public:
	boolean PowerOn (void);

	struct TSim
	{
		std::vector<u32> CtrlStatReplies;
		size_t ReadIndex = 0;
		bool FailReadAt = false;
		size_t FailIndex = 0;
		unsigned WriteCount = 0;
		unsigned ReadCount = 0;
		unsigned IdleCount = 0;
		unsigned EndTransactions = 0;
	} m_Sim;

	void Reset (std::vector<u32> Replies, bool bFailRead = false, size_t nFailIndex = 0)
	{
		m_Sim = TSim {};
		m_Sim.CtrlStatReplies = std::move (Replies);
		m_Sim.FailReadAt = bFailRead;
		m_Sim.FailIndex = nFailIndex;
	}

private:
	boolean WriteData (u8 nRequest, u32 nData)
	{
		(void) nData;
		assert (nRequest == WR_DP_ABORT || nRequest == WR_DP_SELECT
			|| nRequest == WR_DP_CTRL_STAT);
		++m_Sim.WriteCount;
		return TRUE;
	}

	boolean ReadData (u8 nRequest, u32 *pData)
	{
		assert (nRequest == RD_DP_CTRL_STAT);
		if (m_Sim.FailReadAt && m_Sim.ReadIndex == m_Sim.FailIndex)
		{
			++m_Sim.EndTransactions;
			return FALSE;
		}
		++m_Sim.ReadCount;
		if (m_Sim.ReadIndex < m_Sim.CtrlStatReplies.size ())
		{
			*pData = m_Sim.CtrlStatReplies[m_Sim.ReadIndex++];
		}
		else
		{
			*pData = 0;
		}
		return TRUE;
	}

	void WriteIdle (void)
	{
		++m_Sim.IdleCount;
	}

	void EndTransaction (void)
	{
		++m_Sim.EndTransactions;
	}
};

#include "poweron.inc"

int main (void)
{
	CSWDLoader Loader;
	const u32 nBothAck = DP_CTRL_STAT_CDBGPWRUPACK | DP_CTRL_STAT_CSYSPWRUPACK;

	// 1. Immediate ACK on first read succeeds without extra idle cycles.
	Loader.Reset ({nBothAck});
	assert (Loader.PowerOn ());
	assert (Loader.m_Sim.WriteCount == 3);
	assert (Loader.m_Sim.ReadCount == 1);
	assert (Loader.m_Sim.IdleCount == 0);
	assert (Loader.m_Sim.EndTransactions == 0);

	// 2. Delayed ACK (neither -> debug only -> system only -> both) polls and succeeds.
	Loader.Reset ({0, DP_CTRL_STAT_CDBGPWRUPACK, DP_CTRL_STAT_CSYSPWRUPACK, nBothAck});
	assert (Loader.PowerOn ());
	assert (Loader.m_Sim.ReadCount == 4);
	assert (Loader.m_Sim.IdleCount == 3);
	assert (Loader.m_Sim.EndTransactions == 0);

	// 3. ACK arriving on the final retry attempt still succeeds.
	std::vector<u32> Late (SWD_PWRUP_RETRIES - 1, DP_CTRL_STAT_CDBGPWRUPACK);
	Late.push_back (nBothAck);
	Loader.Reset (Late);
	assert (Loader.PowerOn ());
	assert (Loader.m_Sim.ReadCount == SWD_PWRUP_RETRIES);
	assert (Loader.m_Sim.IdleCount == SWD_PWRUP_RETRIES - 1);
	assert (Loader.m_Sim.EndTransactions == 0);

	// 4. Missing ACK exhausts SWD_PWRUP_RETRIES and calls EndTransaction once.
	Loader.Reset (std::vector<u32> (SWD_PWRUP_RETRIES + 5, DP_CTRL_STAT_CDBGPWRUPACK));
	assert (!Loader.PowerOn ());
	assert (Loader.m_Sim.ReadCount == SWD_PWRUP_RETRIES);
	assert (Loader.m_Sim.IdleCount == SWD_PWRUP_RETRIES);
	assert (Loader.m_Sim.EndTransactions == 1);

	// 5. ReadData failure returns FALSE without double-ending the transaction.
	Loader.Reset ({0, 0}, true, 1);
	assert (!Loader.PowerOn ());
	assert (Loader.m_Sim.ReadCount == 1);
	assert (Loader.m_Sim.IdleCount == 1);
	assert (Loader.m_Sim.EndTransactions == 1);

	puts ("PASS CSWDLoader::PowerOn() CDBGPWRUPACK/CSYSPWRUPACK polling");
	return 0;
}
