// Hosted EKA2: syborg-snd on the hosted board. The register map, status bits and interrupt are QEMU's
// (src/qemu-syborg/hw/arm/syborg_audio.c): 16 slots, each a guest ring. PCM slots are mixed to 48 kHz
// stereo, slot GAIN and MASTER_VOLUME applied, and the result written to HOST_SND when that file is
// set (the Android app plays it). Without HOST_SND the rings still drain at the playback rate so a
// guest pacing on READ_POS runs (the start-up tone). Encoded MP3/AAC rings drain silently at a
// nominal byte rate: this board has no decoder. RAPIDO write positions arrive from the fake modem
// (HostedSndRingWritten). Original work for qembian.

#include "../include/hosted_layout.h"
#include "../include/hsnd_shm.h"
#include <kernel/kern_priv.h>

extern TInt HostedIoAttach(TUint32 aBase, TUint32 aSize, TUint32 (*aRead)(TAny*, TUint32),
                           void (*aWrite)(TAny*, TUint32, TUint32), TAny* aCtx);
extern void HostedRaiseIrq(TInt aIrq);
extern void HostedLowerIrq(TInt aIrq);
extern TLinAddr HostedPhysicalToLinear(TPhysAddr aPhys, TUint32 aSize);

static const TUint32 KSndIo = HOSTED_IO_BASE + 0x0e * 0x1000;	// KHwSVPAudioDevice
static const TInt KSndIrq = 13;
static const TInt KSlots = 16;
static const TUint32 KId = 0xc51d0012u;
static const TUint32 KOutRate = 48000;
static const TInt KChunk = 256;
enum { ST_RUN = 1, ST_EOS = 2, ST_UNDER = 4, ST_ERR = 8, ST_WM = 16, ST_PAUSE = 32 };
enum { F_S16 = 0, F_S8 = 1, F_ALAW = 2, F_MP3 = 3, F_AAC = 4, F_S24_32 = 5, F_S32 = 6 };
static const TUint32 KEncodedBytesPerSec = 16000;	// MP3/AAC without a decoder: ~128 kbit/s
static const TUint32 KHostLeadFrames = 4800;		// 100 ms of mixed PCM kept for the host player
static const TUint64 KHostStallNs = 400000000ull;	// host not reading: drain so the guest does not hang

struct SSlot
	{
	TUint32 iFormat, iSwap16, iRate, iChannels, iRingAddr, iRingSize, iWatermark, iGain, iClass, iStatus, iPlanar;
	TUint64 iWpos, iRpos, iFrames;
	TBool iEosSet, iWmArmed;
	TUint64 iDebt;			// encoded drain owed, in bytes * 1e9
	TUint32 iPhase;			// resampler phase in 1/65536 input frames
	TInt32 iPrev[2], iCur[2];
	TBool iPrimed;
	};
static SSlot Slots[KSlots];
static TUint32 IntStatus, IntEnable, Master = 256, Route;
static TUint64 Clock;		// 48 kHz frames since start
static volatile TInt Lock;
static volatile TInt PumpSeq;
static volatile TInt PumpTid;
static TUint64 LastNs;
static TUint64 MixDebt;		// output frames owed, in frames * 1e9

static volatile TUint32* OutShm;
static TInt16* OutPcm;
static TUint32 OutFrames;
static TUint64 OutReadSeen;
static TUint64 OutReadNs;

static TUint32 ToneHz, ToneLeft, ToneLen, TonePhase, ToneGain;

static const TInt16 SineTab[256] = {
	0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793,
	12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403,
	22005, 22594, 23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510,
	28898, 29268, 29621, 29956, 30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285,
	32412, 32521, 32609, 32678, 32728, 32757, 32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285,
	32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571, 30273, 29956, 29621, 29268, 28898, 28510,
	28105, 27683, 27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731, 23170, 22594, 22005, 21403,
	20787, 20159, 19519, 18868, 18204, 17530, 16846, 16151, 15446, 14732, 14010, 13279, 12539, 11793,
	11039, 10278, 9512, 8739, 7962, 7179, 6393, 5602, 4808, 4011, 3212, 2410, 1608, 804, 0, -804,
	-1608, -2410, -3212, -4011, -4808, -5602, -6393, -7179, -7962, -8739, -9512, -10278, -11039, -11793,
	-12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159, -20787, -21403,
	-22005, -22594, -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790, -27245, -27683, -28105, -28510,
	-28898, -29268, -29621, -29956, -30273, -30571, -30852, -31113, -31356, -31580, -31785, -31971, -32137, -32285,
	-32412, -32521, -32609, -32678, -32728, -32757, -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285,
	-32137, -31971, -31785, -31580, -31356, -31113, -30852, -30571, -30273, -29956, -29621, -29268, -28898, -28510,
	-28105, -27683, -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731, -23170, -22594, -22005, -21403,
	-20787, -20159, -19519, -18868, -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279, -12539, -11793,
	-11039, -10278, -9512, -8739, -7962, -7179, -6393, -5602, -4808, -4011, -3212, -2410, -1608, -804
	};

static void Acquire() { while (__atomic_exchange_n(&Lock, 1, __ATOMIC_ACQUIRE)) hsys(SYS_sched_yield); }
static void Release() { __atomic_store_n(&Lock, 0, __ATOMIC_RELEASE); }
// A nanothread holds the device lock with interrupts disabled: an interrupt suspends the running nanothread,
// and an ISR that reads this device would then spin for ever on the lock it holds. Bug 2026-11-12: ehwa's
// sound ISR reads the status register; start-up deadlocked at the start-up tone (kn_efile hang dump).
// ISRs and the host helper threads (timers, pump) only take the spinlock.
static TInt Enter()
	{
	TInt irq = -1;
	if (LxSelf() && LxSelf()->iNThread && NKern::CurrentContext() != NKern::EInterrupt)
		irq = NKern::DisableAllInterrupts();
	Acquire();
	return irq;
	}

static void Leave(TInt aIrq)
	{
	Release();
	if (aIrq >= 0)
		NKern::RestoreInterrupts(aIrq);
	}

static void UpdateIrq()
	{
	if (IntStatus & IntEnable)
		HostedRaiseIrq(KSndIrq);
	else
		HostedLowerIrq(KSndIrq);
	}

static void Raise(TInt k, TUint32 aBits)
	{
	Slots[k].iStatus |= aBits;
	IntStatus |= 1u << k;
	UpdateIrq();
	}

static TBool Encoded(const SSlot& s) { return s.iFormat == F_MP3 || s.iFormat == F_AAC; }
static TUint32 FrameBytes(const SSlot& s)
	{
	return (s.iFormat == F_S16 ? 2 : s.iFormat >= F_S24_32 ? 4 : 1) * (s.iChannels == 2 ? 2 : 1);
	}
static TUint32 Unit(const SSlot& s)
	{
	if (Encoded(s))
		return 1;
	return s.iPlanar && s.iChannels == 2 ? s.iPlanar * FrameBytes(s) : FrameBytes(s);
	}
static TUint32 Queued(const SSlot& s)
	{
	TUint64 q = s.iWpos > s.iRpos ? s.iWpos - s.iRpos : 0;
	return q > s.iRingSize ? s.iRingSize : (TUint32)q;
	}
static TUint32 BytesPerSec(const SSlot& s)
	{
	return Encoded(s) ? KEncodedBytesPerSec : s.iRate * FrameBytes(s);
	}

static TInt16 AlawToS16(TUint8 a)
	{
	a ^= 0x55;
	TInt t = (a & 0x0f) << 4, seg = (a & 0x70) >> 4;
	t += seg ? 0x108 : 8;
	if (seg > 1)
		t <<= seg - 1;
	return (TInt16)((a & 0x80) ? t : -t);
	}

static TInt32 SampleAt(const SSlot& s, const TUint8* b)
	{
	switch (s.iFormat)
		{
	case F_S16: return (TInt16)(b[0] | b[1] << 8);
	case F_S8: return (TInt8)b[0] << 8;
	case F_ALAW: return AlawToS16(b[0]);
	case F_S24_32:
		{
		TInt32 v = (TInt32)(b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24) >> 8;
		return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
		}
	default:
		return (TInt32)(b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24) >> 16;
		}
	}

static TBool RingRead(const SSlot& s, TUint64 aAt, TUint8* aBuf, TUint32 aN)
	{
	TLinAddr lin = HostedPhysicalToLinear(s.iRingAddr, s.iRingSize);
	if (!lin || !s.iRingSize)
		return EFalse;
	while (aN)
		{
		TUint32 off = (TUint32)(aAt % s.iRingSize);
		TUint32 m = aN < s.iRingSize - off ? aN : s.iRingSize - off;
		memcpy(aBuf, (const void*)(lin + off), m);
		aBuf += m;
		aAt += m;
		aN -= m;
		}
	return ETrue;
	}

static TBool PcmNext(SSlot& s, TInt32 aF[2])
	{
	TUint32 fb = FrameBytes(s), unit = Unit(s);
	TUint8 tmp[8192];
	if (s.iPlanar && s.iChannels == 2)
		{
		TUint32 ss = fb / 2, at = (TUint32)(s.iRpos % unit);
		TUint64 base = s.iRpos - at;
		if (Queued(s) + at < unit || unit > sizeof tmp)
			return EFalse;
		if (!RingRead(s, base, tmp, unit))
			return EFalse;
		aF[0] = SampleAt(s, tmp + at);
		aF[1] = SampleAt(s, tmp + s.iPlanar * ss + at);
		s.iRpos += ss;
		if (at + ss >= s.iPlanar * ss)
			s.iRpos += s.iPlanar * ss;
		return ETrue;
		}
	if (Queued(s) < fb)
		return EFalse;
	if (!RingRead(s, s.iRpos, tmp, fb))
		return EFalse;
	s.iRpos += fb;
	aF[0] = SampleAt(s, tmp);
	aF[1] = s.iChannels == 2 ? SampleAt(s, tmp + fb / 2) : aF[0];
	return ETrue;
	}

static TBool Drained(const SSlot& s)
	{
	if (Encoded(s))
		return Queued(s) == 0;
	return Queued(s) < Unit(s);
	}

static void SlotEvents(TInt k, TInt aProduced, TInt aWant)
	{
	SSlot& s = Slots[k];
	TUint32 freeBytes = s.iRingSize - Queued(s);
	if (s.iWmArmed && s.iWatermark && freeBytes >= s.iWatermark)
		{
		s.iWmArmed = EFalse;
		Raise(k, ST_WM);
		}
	if (aProduced >= aWant)
		return;
	if (s.iEosSet && Drained(s))
		{
		s.iRpos = s.iWpos;
		s.iEosSet = EFalse;
		s.iStatus &= ~ST_RUN;
		Raise(k, ST_EOS);
		}
	else if (!s.iEosSet)
		s.iStatus |= ST_UNDER;
	}

static TInt MixSlot(TInt k, TInt32* aAcc, TInt aN)
	{
	SSlot& s = Slots[k];
	TInt32 gain = (TInt32)s.iGain;
	if (Encoded(s))
		{
		s.iDebt += (TUint64)aN * BytesPerSec(s) * 1000000000ull / KOutRate;
		TUint64 want = s.iDebt / 1000000000ull;
		TUint32 can = Queued(s);
		TUint64 take = want < can ? want : can;
		s.iRpos += take;
		s.iDebt -= take * 1000000000ull;
		if (take < want)
			s.iDebt = 0;
		s.iFrames += aN;
		return aN;
		}
	if (!s.iRate)
		return 0;
	TUint32 step = (TUint32)(((TUint64)s.iRate << 16) / KOutRate);
	if (!s.iPrimed)
		{
		if (!PcmNext(s, s.iCur))
			return 0;
		s.iPrev[0] = s.iCur[0];
		s.iPrev[1] = s.iCur[1];
		s.iPrimed = ETrue;
		s.iPhase = 0;
		}
	TInt i = 0;
	for (; i < aN; ++i)
		{
		while (s.iPhase >= 0x10000)
			{
			TInt32 f[2];
			if (!PcmNext(s, f))
				return i;
			s.iPrev[0] = s.iCur[0];
			s.iPrev[1] = s.iCur[1];
			s.iCur[0] = f[0];
			s.iCur[1] = f[1];
			s.iPhase -= 0x10000;
			s.iFrames++;
			}
		TInt32 fr = (TInt32)s.iPhase;
		TInt32 l = s.iPrev[0] + (TInt32)(((TInt64)(s.iCur[0] - s.iPrev[0]) * fr) >> 16);
		TInt32 r = s.iPrev[1] + (TInt32)(((TInt64)(s.iCur[1] - s.iPrev[1]) * fr) >> 16);
		aAcc[2 * i] += l * gain >> 8;
		aAcc[2 * i + 1] += r * gain >> 8;
		s.iPhase += step;
		}
	return aN;
	}

static void MixTone(TInt32* aAcc, TInt aN)
	{
	if (!ToneLeft || !ToneHz)
		return;
	TUint32 inc = (TUint32)(((TUint64)ToneHz << 32) / KOutRate);
	for (TInt i = 0; i < aN && ToneLeft; ++i, --ToneLeft)
		{
		TUint32 pos = ToneLen - ToneLeft, fade = KOutRate / 250;
		TUint32 env = pos < fade ? pos : fade;
		if (ToneLeft < env)
			env = ToneLeft;
		TInt32 v = SineTab[TonePhase >> 24];
		v = (TInt32)(((TInt64)v * env / fade) * ToneGain / 256);
		aAcc[2 * i] += v;
		aAcc[2 * i + 1] += v;
		TonePhase += inc;
		}
	}

static TUint32 HostQueued()
	{
	if (!OutShm)
		return 0;
	TUint32 w = __atomic_load_n(&OutShm[HSND_W_WRITE], __ATOMIC_ACQUIRE);
	TUint32 r = __atomic_load_n(&OutShm[HSND_W_READ], __ATOMIC_ACQUIRE);
	return w - r;
	}

static TBool HostLive(TUint64 aNow)
	{
	if (!OutShm)
		return EFalse;
	TUint32 r = __atomic_load_n(&OutShm[HSND_W_READ], __ATOMIC_ACQUIRE);
	if (r != OutReadSeen)
		{
		OutReadSeen = r;
		OutReadNs = aNow;
		return ETrue;
		}
	return OutReadNs && aNow - OutReadNs < KHostStallNs;
	}

static void WriteHost(const TInt16* aPcm, TInt aN)
	{
	if (!OutShm || !OutPcm || !OutFrames)
		return;
	TUint32 w = OutShm[HSND_W_WRITE];
	TUint32 queued = w - OutShm[HSND_W_READ];
	if (queued > OutFrames)
		queued = OutFrames;
	TUint32 room = OutFrames - queued;
	TUint32 n = (TUint32)aN < room ? (TUint32)aN : room;
	for (TUint32 i = 0; i < n; ++i)
		{
		TUint32 at = (w + i) % OutFrames;
		OutPcm[2 * at] = aPcm[2 * i];
		OutPcm[2 * at + 1] = aPcm[2 * i + 1];
		}
	__atomic_store_n(&OutShm[HSND_W_WRITE], w + n, __ATOMIC_RELEASE);
	OutShm[HSND_W_MASTER] = Master;
	OutShm[HSND_W_ROUTE] = Route;
	OutShm[HSND_W_MIXED] = (TUint32)Clock;
	}

static void MixFrames(TInt aN)
	{
	TInt32 acc[KChunk * 2];
	TInt16 pcm[KChunk * 2];
	while (aN > 0)
		{
		TInt n = aN < KChunk ? aN : KChunk;
		memset(acc, 0, n * 8);
		for (TInt k = 0; k < KSlots; ++k)
			{
			SSlot& s = Slots[k];
			if (!(s.iStatus & ST_RUN) || (s.iStatus & ST_PAUSE))
				continue;
			TInt got = MixSlot(k, acc, n);
			SlotEvents(k, got, n);
			}
		MixTone(acc, n);
		for (TInt i = 0; i < 2 * n; ++i)
			{
			TInt32 v = (TInt32)(((TInt64)acc[i] * Master) >> 8);
			pcm[i] = (TInt16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
			}
		Clock += n;
		WriteHost(pcm, n);
		aN -= n;
		}
	}

static void Start(TInt k)
	{
	SSlot& s = Slots[k];
	s.iStatus &= ~(ST_RUN | ST_PAUSE);
	s.iEosSet = EFalse;
	s.iWpos = s.iRpos = s.iFrames = 0;
	s.iDebt = 0;
	s.iPhase = 0;
	s.iPrimed = EFalse;
	s.iWmArmed = ETrue;
	TBool ok = s.iRingSize >= 16 && s.iRingSize <= 16 * 1024 * 1024 && s.iFormat <= F_S32 &&
	           (Encoded(s) || (s.iRate && s.iRate <= 192000));
	if (ok && s.iPlanar)
		{
		TUint32 unit = s.iPlanar * FrameBytes(s);
		ok = s.iChannels == 2 && unit <= 8192 && unit <= s.iRingSize;
		}
	if (!ok)
		{
		s.iStatus = ST_ERR;
		Raise(k, ST_ERR);
		return;
		}
	s.iStatus = ST_RUN;
	}

// mix what the elapsed time (or the host player's room) has played; events as syborg_audio.c
static void Pump()
	{
	TUint64 now = hnow_ns();
	TUint64 dt = LastNs ? now - LastNs : 0;
	LastNs = now;
	if (dt > 100000000ull)
		dt = 100000000ull;			// a stopped VM: do not drain everything at once
	MixDebt += dt * KOutRate;
	TUint32 want = (TUint32)(MixDebt / 1000000000ull);
	MixDebt -= (TUint64)want * 1000000000ull;
	if (OutShm && HostLive(now))
		{
		TUint32 queued = HostQueued();
		TUint32 room = queued < KHostLeadFrames ? KHostLeadFrames - queued : 0;
		if (want > room)
			want = room;
		}
	if (want)
		MixFrames((TInt)want);
	}

static TBool AnyRunning()
	{
	if (ToneLeft)
		return ETrue;
	for (TInt k = 0; k < KSlots; ++k)
		if ((Slots[k].iStatus & ST_RUN) && !(Slots[k].iStatus & ST_PAUSE))
			return ETrue;
	return EFalse;
	}

static int PumpThread(void*)
	{
	hsys(SYS_prctl, 15 /* PR_SET_NAME */, "h-sndpump");	// its name in the Linux view (lxtop)
	for (;;)
		{
		TInt seq = __atomic_load_n(&PumpSeq, __ATOMIC_SEQ_CST);
		Acquire();
		Pump();
		TBool busy = AnyRunning();
		if (!busy)
			LastNs = 0;
		Release();
		if (busy)
			hsleep_us(5000);			// 5 ms steps while something plays
		else
			hpfutex_wait(&PumpSeq, seq);	// idle until a slot starts
		}
	}

static void Wake()
	{
	__atomic_add_fetch(&PumpSeq, 1, __ATOMIC_SEQ_CST);
	hpfutex_wake(&PumpSeq, 1);
	}

static TUint32 SndRead(TAny*, TUint32 aOff)
	{
	TInt irq = Enter();
	Pump();
	TUint32 v = 0;
	if (aOff >= 0x100)
		{
		TInt k = (aOff - 0x100) / 0x40;
		if (k < KSlots)
			{
			SSlot& s = Slots[k];
			switch ((aOff & 0x3f) >> 2)
				{
			case 1: v = s.iFormat | s.iSwap16 << 8; break;
			case 2: v = s.iRate; break;
			case 3: v = s.iChannels; break;
			case 4: v = s.iRingAddr; break;
			case 5: v = s.iRingSize; break;
			case 6: v = (TUint32)s.iWpos; break;
			case 7: v = (TUint32)s.iRpos; break;
			case 8: v = s.iWatermark; break;
			case 9: v = s.iGain; break;
			case 10: v = s.iClass; break;
			case 11: v = s.iStatus; s.iStatus &= ~ST_UNDER; break;
			case 12: v = (TUint32)s.iFrames; break;
			case 13: v = (TUint32)(s.iFrames >> 32); break;
			case 14: v = s.iPlanar; break;
			default: break;
				}
			}
		}
	else
		{
		switch (aOff >> 2)
			{
		case 0: v = KId; break;
		case 1: v = KSlots << 8 | 1 | 2 | 4; break;	// "MP3/AAC decoders": encoded streams drain silently
		                                        	// at a nominal rate (ehwa refuses those nodes otherwise)
		case 2: v = (TUint32)Clock; break;
		case 3: v = (TUint32)(Clock >> 32); break;
		case 4: v = Master; break;
		case 5: v = Route; break;
		case 6: v = IntStatus; break;
		case 7: v = IntEnable; break;
		case 8: v = KSlots - 1; break;
		default: break;
			}
		}
	Leave(irq);
	return v;
	}

static void SndWrite(TAny*, TUint32 aOff, TUint32 v)
	{
	TInt irq = Enter();
	Pump();
	if (aOff >= 0x100)
		{
		TInt k = (aOff - 0x100) / 0x40;
		if (k < KSlots)
			{
			SSlot& s = Slots[k];
			TBool running = s.iStatus & ST_RUN;
			TInt r = (aOff & 0x3f) >> 2;
			if (r == 0)
				{
				if (v & 2) { s.iStatus &= ~(ST_RUN | ST_PAUSE); s.iEosSet = EFalse; }
				if (v & 1) Start(k);
				if (v & 4) s.iStatus |= ST_PAUSE;
				if (v & 8) s.iStatus &= ~ST_PAUSE;
				if (v & 16) { s.iEosSet = ETrue; s.iStatus &= ~ST_EOS; }
				Wake();
				}
			else if (r == 6)
				{
				if (running)
					{
					TUint32 d = v - (TUint32)s.iWpos;
					if (d <= s.iRingSize - Queued(s))
						{
						s.iWpos += d;
						s.iWmArmed = ETrue;
						s.iStatus &= ~ST_WM;
						}
					}
				}
			else if (r == 8) { s.iWatermark = v; s.iWmArmed = ETrue; }
			else if (r == 9) s.iGain = v < 1024 ? v : 1024;
			else if (r == 10) s.iClass = v;
			else if (!running)
				{
				if (r == 1) { s.iFormat = v & 0xff; s.iSwap16 = (v >> 8) & 1; }
				else if (r == 2) s.iRate = v;
				else if (r == 3) s.iChannels = v == 1 ? 1 : 2;
				else if (r == 4) s.iRingAddr = v;
				else if (r == 5) s.iRingSize = v;
				else if (r == 14) s.iPlanar = v;
				}
			}
		}
	else
		{
		switch (aOff >> 2)
			{
		case 4: Master = v < 1024 ? v : 1024; break;
		case 5: Route = v; break;
		case 6: IntStatus &= ~v; UpdateIrq(); break;
		case 7: IntEnable = v; UpdateIrq(); break;
		default: break;
			}
		}
	Leave(irq);
	}

// RAPIDO: the engine reports its write position through the fake modem (F3 0x34)
TBool HostedSndRingWritten(TInt aSlot, TUint32 aPos, TUint64* aTarget)
	{
	TInt irq = Enter();
	Pump();
	TBool ok = EFalse;
	if (aSlot >= 0 && aSlot < KSlots && (Slots[aSlot].iStatus & ST_RUN) && Slots[aSlot].iRingSize)
		{
		SSlot& s = Slots[aSlot];
		TUint32 size = s.iRingSize;
		TUint32 d = ((aPos % size) + size - (TUint32)(s.iWpos % size)) % size;
		TUint32 room = size - Queued(s);
		if (d > room)
			{
			TUint32 unit = Unit(s), drop = d - room;
			drop = (drop + unit - 1) / unit * unit;
			TUint32 q = Queued(s);
			s.iRpos += drop < q ? drop : q;
			s.iPrimed = EFalse;
			}
		s.iWpos += d;
		if (s.iWpos > s.iRpos + size)
			s.iRpos = s.iWpos - size;
		s.iWmArmed = ETrue;
		if (aTarget)
			*aTarget = s.iWpos;
		ok = ETrue;
		Wake();
		}
	Leave(irq);
	return ok;
	}

TUint32 HostedSndPending(TInt aSlot, TUint64 aTarget)
	{
	TInt irq = Enter();
	Pump();
	TUint32 v = 0;
	if (aSlot >= 0 && aSlot < KSlots && (Slots[aSlot].iStatus & ST_RUN) && aTarget > Slots[aSlot].iRpos)
		{
		TUint64 d = aTarget - Slots[aSlot].iRpos;
		v = d > 0xffffffffull ? 0xffffffffu : (TUint32)d;
		}
	Leave(irq);
	return v;
	}

TUint32 HostedSndRingSize(TInt aSlot)
	{
	TInt irq = Enter();
	TUint32 v = (aSlot >= 0 && aSlot < KSlots) ? Slots[aSlot].iRingSize : 0;
	Leave(irq);
	return v;
	}

void HostedSndBeep(TUint32 aHz, TUint32 aMs, TUint32 aGain)
	{
	if (!aHz || aHz >= KOutRate / 2 || !aMs || aMs > 10000)
		return;
	TInt irq = Enter();
	ToneHz = aHz;
	ToneLen = ToneLeft = KOutRate / 1000 * aMs;
	TonePhase = 0;
	ToneGain = aGain < 256 ? aGain : 256;
	Wake();
	Leave(irq);
	}

static TInt MapOutput(const char* aPath)
	{
	TInt fd = hsys(SYS_openat, -100, aPath, 2 /* O_RDWR */, 0);
	if (fd < 0)
		return KErrNotFound;
	TInt size = (TInt)hlseek(fd, 0, 2 /* SEEK_END */);
	if (size < (TInt)HSND_FILE_BYTES)
		{
		hsys(SYS_close, fd);
		return KErrArgument;
		}
	TAny* m = hmmap(0, HSND_FILE_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	hsys(SYS_close, fd);
	if (HMAP_FAILED(m))
		return KErrNoMemory;
	OutShm = (volatile TUint32*)m;
	OutPcm = (TInt16*)((TUint8*)m + HSND_PCM_OFF);
	OutFrames = HSND_FRAMES;
	OutShm[HSND_W_MAGIC] = HSND_MAGIC;
	OutShm[HSND_W_VERSION] = HSND_VERSION;
	OutShm[HSND_W_RATE] = HSND_RATE;
	OutShm[HSND_W_CHANNELS] = HSND_CHANNELS;
	OutShm[HSND_W_FRAMES] = HSND_FRAMES;
	OutShm[HSND_W_WRITE] = 0;
	OutShm[HSND_W_READ] = 0;
	OutShm[HSND_W_MASTER] = Master;
	OutShm[HSND_W_ROUTE] = Route;
	OutShm[HSND_W_FLAGS] = 1;
	OutShm[HSND_W_UNDER] = 0;
	OutShm[HSND_W_MIXED] = 0;
	OutReadSeen = 0;
	OutReadNs = hnow_ns();
	hprintf("HOSTED: sound output in shared memory %s (%u frames)\n", aPath, OutFrames);
	return KErrNone;
	}

// the sound device on the board (before boot)
TInt HostedSndAttach()
	{
	for (TInt k = 0; k < KSlots; ++k)
		Slots[k].iGain = 256;
	if (const char* path = hgetenv("HOST_SND"))
		{
		TInt r = MapOutput(path);
		if (r != KErrNone)
			hprintf("HOSTED: sound output %s failed (%d): silent sink\n", path, r);
		}
	TAny* stack = hmmap(0, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (HMAP_FAILED(stack) || hthread(&PumpThread, NULL, stack, 0x10000, &PumpTid) < 0)
		return KErrNoMemory;
	return HostedIoAttach(KSndIo, 0x1000, &SndRead, &SndWrite, NULL);
	}
