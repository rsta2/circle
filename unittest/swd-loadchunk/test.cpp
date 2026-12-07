// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <vector>

using u8 = uint8_t;
using u32 = uint32_t;
using boolean = bool;
#define TRUE true
#define FALSE false
#define LOGERR(...) ((void) 0)

#include "swd_defs.inc"

// Simulated ADIv5 MEM-AP with 1 KiB TAR auto-increment wraparound.
// Mirrors IHI 0031E C2.2.2: bits [9:0] wrap without carry into bit 10.
class CSWDLoader
{
public:
	boolean LoadChunk (const void *pChunk, size_t nChunkSize, u32 nAddress);

	static constexpr u32 BaseAddr = 0x20000000U;
	static constexpr size_t RamWords = 2048;

	struct TSim
	{
		u32 Ram[RamWords] {};
		u32 Tar = 0;
		bool InTransaction = false;
		unsigned WordsInBurst = 0;
		unsigned MaxWordsInBurst = 0;
		unsigned BeginCount = 0;
		unsigned EndCount = 0;
		bool FailReadMem = false;
		bool FailWriteDrwAt = false;
		unsigned WriteDrwCount = 0;
		unsigned FailDrwIndex = 0;
	} m_Sim;

	void Reset (void)
	{
		m_Sim = TSim {};
	}

private:
	void BeginTransaction (void)
	{
		assert (!m_Sim.InTransaction);
		m_Sim.InTransaction = true;
		m_Sim.WordsInBurst = 0;
		++m_Sim.BeginCount;
	}

	void EndTransaction (void)
	{
		assert (m_Sim.InTransaction);
		m_Sim.InTransaction = false;
		++m_Sim.EndCount;
	}

	boolean WriteData (u8 nRequest, u32 nData)
	{
		assert (m_Sim.InTransaction);
		if (nRequest == WR_AP_TAR)
		{
			m_Sim.Tar = nData;
			return TRUE;
		}
		if (nRequest == WR_AP_DRW)
		{
			if (m_Sim.FailWriteDrwAt && m_Sim.WriteDrwCount == m_Sim.FailDrwIndex)
			{
				EndTransaction ();
				return FALSE;
			}
			++m_Sim.WriteDrwCount;
			++m_Sim.WordsInBurst;
			if (m_Sim.WordsInBurst > m_Sim.MaxWordsInBurst)
			{
				m_Sim.MaxWordsInBurst = m_Sim.WordsInBurst;
			}
			assert (m_Sim.Tar >= BaseAddr
				&& m_Sim.Tar < BaseAddr + RamWords * 4U);
			m_Sim.Ram[(m_Sim.Tar - BaseAddr) / 4U] = nData;
			// ADIv5 1 KiB auto-increment wraparound on bits [9:0].
			m_Sim.Tar = (m_Sim.Tar & ~0x3FFU) | ((m_Sim.Tar + 4U) & 0x3FFU);
			return TRUE;
		}
		assert (false && "Unexpected request");
		return FALSE;
	}

	boolean ReadMem (u32 nAddress, u32 *pData)
	{
		assert (m_Sim.InTransaction);
		if (m_Sim.FailReadMem)
		{
			EndTransaction ();
			return FALSE;
		}
		assert (nAddress >= BaseAddr && nAddress < BaseAddr + RamWords * 4U);
		*pData = m_Sim.Ram[(nAddress - BaseAddr) / 4U];
		return TRUE;
	}
};

#include "loadchunk.inc"

int main (void)
{
	CSWDLoader Loader;

	// 1. Unaligned-to-1KiB write crossing a 1 KiB boundary (0x200003EC, 128 bytes).
	// Without 1 KiB boundary clamping, ADIv5 TAR auto-increment wraps to 0x20000000.
	Loader.Reset ();
	Loader.m_Sim.Ram[0] = 0xA5A5A5A5U;
	std::vector<u32> Data (32);
	for (size_t i = 0; i < Data.size (); ++i)
	{
		Data[i] = 0x10000000U + (u32) i;
	}
	const u32 nUnalignedAddr = CSWDLoader::BaseAddr + 0x3ECU;
	assert (Loader.LoadChunk (Data.data (), Data.size () * 4U, nUnalignedAddr));
	assert (Loader.m_Sim.Ram[0] == 0xA5A5A5A5U);	// Must not be overwritten by TAR wrap!
	for (size_t i = 0; i < Data.size (); ++i)
	{
		assert (Loader.m_Sim.Ram[(0x3ECU / 4U) + i] == Data[i]);
	}
	assert (Loader.m_Sim.MaxWordsInBurst <= SWD_CHUNK_BURST_BYTES / 4U);
	assert (Loader.m_Sim.BeginCount == Loader.m_Sim.EndCount);
	assert (!Loader.m_Sim.InTransaction);

	// 2. Multi-KiB aligned transfer (2560 bytes) stays bounded to SWD_CHUNK_BURST_BYTES.
	Loader.Reset ();
	std::vector<u32> Big (640);
	for (size_t i = 0; i < Big.size (); ++i)
	{
		Big[i] = 0x20000000U + (u32) i;
	}
	assert (Loader.LoadChunk (Big.data (), Big.size () * 4U, CSWDLoader::BaseAddr));
	for (size_t i = 0; i < Big.size (); ++i)
	{
		assert (Loader.m_Sim.Ram[i] == Big[i]);
	}
	assert (Loader.m_Sim.MaxWordsInBurst == SWD_CHUNK_BURST_BYTES / 4U);
	assert (Loader.m_Sim.BeginCount == Loader.m_Sim.EndCount);

	// 3. Zero-length chunk returns TRUE without touching target memory.
	Loader.Reset ();
	u32 nDummy = 0;
	assert (Loader.LoadChunk (&nDummy, 0, CSWDLoader::BaseAddr));
	assert (Loader.m_Sim.BeginCount == 0 && Loader.m_Sim.EndCount == 0);

	// 4. ReadMem verification failure returns FALSE without double EndTransaction().
	Loader.Reset ();
	Loader.m_Sim.FailReadMem = true;
	assert (!Loader.LoadChunk (Data.data (), 16, CSWDLoader::BaseAddr));
	assert (Loader.m_Sim.BeginCount == Loader.m_Sim.EndCount);
	assert (!Loader.m_Sim.InTransaction);

	// 5. Mid-burst WriteData failure returns FALSE cleanly with balanced transactions.
	Loader.Reset ();
	Loader.m_Sim.FailWriteDrwAt = true;
	Loader.m_Sim.FailDrwIndex = 3;
	assert (!Loader.LoadChunk (Data.data (), 64, CSWDLoader::BaseAddr));
	assert (Loader.m_Sim.BeginCount == Loader.m_Sim.EndCount);
	assert (!Loader.m_Sim.InTransaction);

	puts ("PASS CSWDLoader::LoadChunk() 1 KiB TAR boundary, burst sizing and error cleanup");
	return 0;
}
