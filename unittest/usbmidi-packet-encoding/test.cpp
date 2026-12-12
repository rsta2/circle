// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <vector>

using u8 = uint8_t;
using boolean = bool;
#define TRUE true
#define FALSE false

static const char FromMIDI[] = "umidi";

static const unsigned cin_to_length[] = {
	0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1
};

enum TLogSeverity
{
	LogError,
	LogWarning,
	LogNotice,
	LogDebug
};

struct CLogger
{
	unsigned warnings = 0;
	static CLogger *Get (void)
	{
		static CLogger logger;
		return &logger;
	}
	void Write (const char *, TLogSeverity sev, const char *, ...)
	{
		if (sev == LogWarning)
		{
			++warnings;
		}
	}
};

typedef void TMIDIPacketHandlerEx (unsigned nCable, u8 *pPacket, unsigned nLength,
				   unsigned nDevice, void *pParam);

class CUSBMIDIDevice
{
public:
	static const size_t EventPacketSize = 4;
	typedef boolean TSendEventsHandler (const u8 *pData, unsigned nLength, void *pParam);

	CUSBMIDIDevice (void)
	:	m_pPacketHandler (nullptr),
		m_pPacketHandlerParam (nullptr),
		m_pSendEventsHandler (nullptr),
		m_pSendEventsParam (nullptr),
		m_nDeviceNumber (1U)
	{
	}

	void SetSendHandler (TSendEventsHandler *pHandler, void *pParam)
	{
		m_pSendEventsHandler = pHandler;
		m_pSendEventsParam = pParam;
	}

	void SetPacketHandler (TMIDIPacketHandlerEx *pHandler, void *pParam)
	{
		m_pPacketHandler = pHandler;
		m_pPacketHandlerParam = pParam;
	}

	boolean SendEventPackets (const u8 *pData, unsigned nLength);
	boolean SendPlainMIDI (unsigned nCable, const u8 *pData, unsigned nLength,
			       unsigned nChunkSize = 0);
	boolean CallPacketHandler (u8 *pData, unsigned nLength);

private:
	TMIDIPacketHandlerEx *m_pPacketHandler;
	void *m_pPacketHandlerParam;
	TSendEventsHandler *m_pSendEventsHandler;
	void *m_pSendEventsParam;
	unsigned m_nDeviceNumber;
};

#include "usbmidi_extracted.inc"

struct TSendCapture
{
	std::vector<u8> bytes;
	std::vector<unsigned> chunkLengths;
};

static boolean CaptureSend (const u8 *pData, unsigned nLength, void *pParam)
{
	auto *cap = static_cast<TSendCapture *> (pParam);
	cap->chunkLengths.push_back (nLength);
	cap->bytes.insert (cap->bytes.end (), pData, pData + nLength);
	return TRUE;
}

struct TRecvPacket
{
	unsigned cable;
	std::vector<u8> bytes;
};

static void CaptureRecv (unsigned nCable, u8 *pPacket, unsigned nLength,
			 unsigned, void *pParam)
{
	assert (nLength >= 1U && nLength <= 3U);
	auto *out = static_cast<std::vector<TRecvPacket> *> (pParam);
	out->push_back ({nCable, std::vector<u8> (pPacket, pPacket + nLength)});
}

static void TestRejectNonStatusBytes (void)
{
	CUSBMIDIDevice dev;
	TSendCapture cap;
	dev.SetSendHandler (CaptureSend, &cap);

	// 0x00 and 0x1F previously mapped to cin_to_length[0..1] == 0 and underflowed
	// --nPacketLength to 0xFFFFFFFFU; 0x40 and 0x7F emitted bogus CIN 4/7 packets.
	const u8 badSamples[][3] =
	{
		{ 0x00, 0x3C, 0x64 },
		{ 0x1F, 0x3C, 0x64 },
		{ 0x40, 0x01, 0x02 },
		{ 0x7F, 0x01, 0x02 },
	};

	for (const auto &sample : badSamples)
	{
		cap.bytes.clear ();
		cap.chunkLengths.clear ();
		assert (!dev.SendPlainMIDI (0U, sample, sizeof (sample)));
		assert (cap.bytes.empty ());
		assert (cap.chunkLengths.empty ());
	}
}

static void TestRealTimeAndSystemCommonCIN (void)
{
	CUSBMIDIDevice dev;
	TSendCapture cap;
	dev.SetSendHandler (CaptureSend, &cap);

	// Tune Request (0xF6) -> CIN 0x5 (Single-byte System Common)
	const u8 tuneReq[] = { 0xF6 };
	assert (dev.SendPlainMIDI (2U, tuneReq, sizeof (tuneReq)));
	assert (cap.bytes == (std::vector<u8> { 0x25, 0xF6, 0x00, 0x00 }));

	// Real-Time messages -> CIN 0xF (USB MIDI 1.0 Table 4-1)
	const u8 rtBytes[] = { 0xF8, 0xFA, 0xFB, 0xFC, 0xFE, 0xFF };
	for (u8 b : rtBytes)
	{
		cap.bytes.clear ();
		assert (dev.SendPlainMIDI (3U, &b, 1U));
		assert (cap.bytes == (std::vector<u8> { 0x3F, b, 0x00, 0x00 }));
	}
}

static void TestLargeSysExHeapFallbackAndChunking (void)
{
	CUSBMIDIDevice dev;
	TSendCapture cap;
	dev.SetSendHandler (CaptureSend, &cap);

	// 1000-byte SysEx (exceeds 256-byte stack fast path -> exercises heap fallback)
	std::vector<u8> sysex (1000U, 0x2AU);
	sysex.front () = 0xF0;
	sysex.back () = 0xF7;

	// 1000 bytes = 333 * 3 + 1 -> 333 CIN-4 packets + 1 CIN-5 packet = 334 * 4 = 1336 bytes
	assert (dev.SendPlainMIDI (1U, sysex.data (), static_cast<unsigned> (sysex.size ()), 0U));
	assert (cap.chunkLengths.size () == 1U);
	assert (cap.bytes.size () == 334U * 4U);
	assert (cap.bytes[0] == 0x14 && cap.bytes[1] == 0xF0);
	assert (cap.bytes[cap.bytes.size () - 4] == 0x15);
	assert (cap.bytes[cap.bytes.size () - 3] == 0xF7);
	assert (cap.bytes[cap.bytes.size () - 2] == 0x00);
	assert (cap.bytes[cap.bytes.size () - 1] == 0x00);

	// Same SysEx sent in 64-byte chunks
	TSendCapture chunked;
	dev.SetSendHandler (CaptureSend, &chunked);
	assert (dev.SendPlainMIDI (1U, sysex.data (), static_cast<unsigned> (sysex.size ()), 64U));
	assert (chunked.bytes == cap.bytes);
	assert (chunked.chunkLengths.size () == 21U);
	for (size_t i = 0; i + 1 < chunked.chunkLengths.size (); ++i)
	{
		assert (chunked.chunkLengths[i] == 64U);
	}
	assert (chunked.chunkLengths.back () == 1336U % 64U);
}

static void TestSendEventPacketsValidation (void)
{
	CUSBMIDIDevice dev;
	TSendCapture cap;
	dev.SetSendHandler (CaptureSend, &cap);

	const u8 pkt[8] = { 0x09, 0x90, 0x3C, 0x64, 0x08, 0x80, 0x3C, 0x00 };
	assert (!dev.SendEventPackets (nullptr, 4U));
	assert (!dev.SendEventPackets (pkt, 0U));
	assert (!dev.SendEventPackets (pkt, 1U));
	assert (!dev.SendEventPackets (pkt, 3U));
	assert (!dev.SendEventPackets (pkt, 5U));
	assert (cap.bytes.empty ());

	assert (dev.SendEventPackets (pkt, 8U));
	assert (cap.bytes.size () == 8U);
}

static void TestCallPacketHandlerSkipsReservedCIN0And1 (void)
{
	CUSBMIDIDevice dev;
	std::vector<TRecvPacket> recvd;
	dev.SetPacketHandler (CaptureRecv, &recvd);

	u8 incoming[] =
	{
		0x00, 0x00, 0x00, 0x00,	// cable 0, CIN 0 (reserved/padding) -> skip
		0x10, 0xAA, 0xBB, 0xCC,	// cable 1, CIN 0 (reserved) -> skip
		0x01, 0x11, 0x22, 0x33,	// cable 0, CIN 1 (reserved) -> skip
		0x21, 0x44, 0x55, 0x66,	// cable 2, CIN 1 (reserved) -> skip
		0x09, 0x90, 0x3C, 0x64,	// cable 0, Note On -> deliver (len 3)
		0x2F, 0xF8, 0x00, 0x00,	// cable 2, Real-Time Clock -> deliver (len 1)
	};

	assert (dev.CallPacketHandler (incoming, sizeof (incoming)));
	assert (recvd.size () == 2U);
	assert (recvd[0].cable == 0U && recvd[0].bytes == (std::vector<u8> { 0x90, 0x3C, 0x64 }));
	assert (recvd[1].cable == 2U && recvd[1].bytes == (std::vector<u8> { 0xF8 }));

	// Buffer containing only reserved CIN 0/1 packets returns FALSE
	recvd.clear ();
	u8 reservedOnly[] = { 0x10, 0x00, 0x00, 0x00, 0x31, 0x00, 0x00, 0x00 };
	assert (!dev.CallPacketHandler (reservedOnly, sizeof (reservedOnly)));
	assert (recvd.empty ());
}

int main (void)
{
	TestRejectNonStatusBytes ();
	TestRealTimeAndSystemCommonCIN ();
	TestLargeSysExHeapFallbackAndChunking ();
	TestSendEventPacketsValidation ();
	TestCallPacketHandlerSkipsReservedCIN0And1 ();
	puts ("PASS CUSBMIDIDevice SendPlainMIDI, SendEventPackets, and CallPacketHandler fixes");
	return 0;
}
