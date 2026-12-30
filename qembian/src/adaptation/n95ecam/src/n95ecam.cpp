// n95ecam.cpp: N95 ECam.dll over the host bridge `camera` service (docs/hostbridge/camera.md).
// CamMojave.exe uses CAEENGINE.DLL, which imports ECam ordinals 2 (CamerasAvailable) and 3 (NewL).
// The original ECam talks to CamServerCore, which dies -19 with no camera hardware. This DLL keeps
// the original CamMojave / CAEENGINE stack and takes frames from the existing host-bridge camera path.
// Original work.
#include <e32base.h>
#include <e32debug.h>
#include <ecam.h>
#include <w32std.h>
#include <fbs.h>
#include "hostbridge_inline.h"
#include "hbcameramap.h"

using namespace HbCamera;

_LIT8(KService, "camera");
const TInt KVfFps = 15;
const TInt KFrameRetryUs = 500000;

#define LOG(...) RDebug::Printf("N95CAM: " __VA_ARGS__)

class CN95Camera;

class CCamAo : public CActive
	{
public:
	enum TKind { EReserve, EPowerOn, EFrame, ECapture, ECaptureRead, ERetry };
	CCamAo(CN95Camera& aCam, TKind aKind) : CActive(EPriorityStandard), iCam(aCam), iKind(aKind), iId(0)
		{ CActiveScheduler::Add(this); }
	~CCamAo() { Cancel(); }
	TRequestStatus& Status() { return iStatus; }
	void Go() { SetActive(); }
	void SelfComplete(TInt aErr) { iStatus = KRequestPending; SetActive(); TRequestStatus* s = &iStatus; User::RequestComplete(s, aErr); }
	TInt iIdValue() const { return iId; }
protected:
	void RunL();
	void DoCancel();
public:
	CN95Camera& iCam;
	TKind iKind;
	TInt iId;
	RTimer iTimer;
	};

class CN95Camera : public CCamera
	{
public:
	static CN95Camera* NewL(MCameraObserver* aObs1, MCameraObserver2* aObs2, TInt aIndex, TInt aPriority);
	~CN95Camera();
	void Done(CCamAo& aAo, TInt aErr);

	void CameraInfo(TCameraInfo& aInfo) const { aInfo = iInfo; }
	void Reserve();
	void Release();
	void PowerOn();
	void PowerOff();
	TInt Handle() { return 0x4E393500 | iIndex; }
	void SetZoomFactorL(TInt aZoom) { iZoom = aZoom; Set(KSetZoom, aZoom); }
	TInt ZoomFactor() const { return iZoom; }
	void SetDigitalZoomFactorL(TInt aZoom) { iDigitalZoom = aZoom; Set(KSetDigitalZoom, aZoom); }
	TInt DigitalZoomFactor() const { return iDigitalZoom; }
	void SetContrastL(TInt aV) { iContrast = aV; Set(KSetContrast, aV); }
	TInt Contrast() const { return iContrast; }
	void SetBrightnessL(TInt aV) { iBrightness = aV; Set(KSetBrightness, aV); }
	TInt Brightness() const { return iBrightness; }
	void SetFlashL(TFlash aFlash) { iFlash = aFlash; Set(KSetFlash, aFlash); }
	TFlash Flash() const { return iFlash; }
	void SetExposureL(TExposure aExposure) { iExposure = aExposure; Set(KSetExposure, aExposure); }
	TExposure Exposure() const { return iExposure; }
	void SetWhiteBalanceL(TWhiteBalance aWb) { iWb = aWb; Set(KSetWhiteBalance, aWb); }
	TWhiteBalance WhiteBalance() const { return iWb; }
	void StartViewFinderDirectL(RWsSession& aWs, CWsScreenDevice& aDevice, RWindowBase& aWindow, TRect& aScreenRect);
	void StartViewFinderDirectL(RWsSession& aWs, CWsScreenDevice& aDevice, RWindowBase& aWindow, TRect& aScreenRect, TRect&)
		{ StartViewFinderDirectL(aWs, aDevice, aWindow, aScreenRect); }
	void StartViewFinderBitmapsL(TSize& aSize);
	void StartViewFinderBitmapsL(TSize& aSize, TRect&) { StartViewFinderBitmapsL(aSize); }
	void StartViewFinderL(TFormat, TSize&) { User::Leave(KErrNotSupported); }
	void StartViewFinderL(TFormat, TSize&, TRect&) { User::Leave(KErrNotSupported); }
	void StopViewFinder();
	TBool ViewFinderActive() const { return iVfMode != EVfNone; }
	void SetViewFinderMirrorL(TBool aMirror) { iMirror = aMirror; }
	TBool ViewFinderMirror() const { return iMirror; }
	void PrepareImageCaptureL(TFormat aFormat, TInt aSizeIndex);
	void PrepareImageCaptureL(TFormat aFormat, TInt aSizeIndex, const TRect&) { PrepareImageCaptureL(aFormat, aSizeIndex); }
	void CaptureImage();
	void CancelCaptureImage();
	void EnumerateCaptureSizes(TSize& aSize, TInt aSizeIndex, TFormat aFormat) const;
	void PrepareVideoCaptureL(TFormat, TInt, TInt, TInt, TInt) { User::Leave(KErrNotSupported); }
	void PrepareVideoCaptureL(TFormat, TInt, TInt, TInt, TInt, const TRect&) { User::Leave(KErrNotSupported); }
	void StartVideoCapture() {}
	void StopVideoCapture() {}
	TBool VideoCaptureActive() const { return EFalse; }
	void EnumerateVideoFrameSizes(TSize& aSize, TInt, TFormat) const { aSize = TSize(0, 0); }
	void EnumerateVideoFrameRates(TReal32& aRate, TInt, TFormat, TInt, TExposure) const { aRate = 0; }
	void GetFrameSize(TSize& aSize) const { aSize = TSize(0, 0); }
	TReal32 FrameRate() const { return 0; }
	TInt BuffersInUse() const { return 0; }
	TInt FramesPerBuffer() const { return 0; }
	void SetJpegQuality(TInt aQuality) { iJpegQuality = aQuality < 1 ? 1 : aQuality > 100 ? 100 : aQuality; }
	TInt JpegQuality() const { return iJpegQuality; }
	TAny* CustomInterface(TUid) { return NULL; }

private:
	enum TVfMode { EVfNone, EVfDirect, EVfBitmaps };
	CN95Camera() : iRxPtr(NULL, 0), iCapRxPtr(NULL, 0), iJpegQuality(90), iFlash(EFlashNone),
		iExposure(EExposureAuto), iWb(EWBAuto) {}
	void ConstructL(MCameraObserver* aObs1, MCameraObserver2* aObs2, TInt aIndex, TInt aPriority);
	TInt Sync(TUint32 aOp, const TDesC8& aIn, TDes8* aOut);
	void Set(TInt aKey, TInt aValue);
	TInt QueryInfo();
	void FillInfo();
	void StartVfL(TInt aW, TInt aH);
	void RequestFrame(TUint32 aOffset);
	void FrameDone(TInt aErr);
	void FrameComplete();
	void CaptureStep(TInt aErr, TBool aRead);
	void CaptureFinished(TInt aErr);
	void ResumeVf();
	void BlitDirect();

	RHostBridgeChannel iCh;
	TBool iChOpen;
	MCameraObserver* iObs1;
	MCameraObserver2* iObs2;
	TInt iIndex, iPriority;
	TInfo iHost;
	TBool iNoHost;
	TInt iVfLastErr;
	TCameraInfo iInfo;
	TBool iReserved, iPowered;
	TInt iZoom, iDigitalZoom, iContrast, iBrightness, iJpegQuality;
	TFlash iFlash;
	TExposure iExposure;
	TWhiteBalance iWb;
	TBool iMirror;
	CCamAo* iReserveAo;
	CCamAo* iPowerAo;
	CCamAo* iFrameAo;
	CCamAo* iCaptureAo;
	CCamAo* iRetryAo;
	TBuf8<16> iReqIn;
	TBuf8<4> iResIn;
	TBuf8<16> iCapIn;
	HBufC8* iRx;
	TPtr8 iRxPtr;
	HBufC8* iCapRx;
	TPtr8 iCapRxPtr;
	TVfMode iVfMode;
	TInt iVfW, iVfH, iVfStride;
	TUint32 iVfAfter;
	TBool iBitmapHeld;
	RWsSession* iWs;
	CWsScreenDevice* iDevice;
	RDrawableWindow* iWindow;
	TRect iScreenRect;
	CFbsBitmap* iVfBitmap;
	TBool iFbsConnected;
	TInt iFrames;
	TBool iVfLost;
	TFormat iCapFormat;
	TInt iCapSize;
	TBool iCapPrepared;
	HBufC8* iCapData;
	TInt iCapTotal, iCapW, iCapH;
	friend class CCamAo;
	};

void CCamAo::RunL()
	{
	iId = 0;
	iCam.Done(*this, iStatus.Int());
	}

void CCamAo::DoCancel()
	{
	if (iKind == ERetry)
		iTimer.Cancel();
	else if (iId > 0)
		iCam.iCh.Cancel(iId);
	iId = 0;
	}

CN95Camera* CN95Camera::NewL(MCameraObserver* aObs1, MCameraObserver2* aObs2, TInt aIndex, TInt aPriority)
	{
	CN95Camera* c = new (ELeave) CN95Camera;
	CleanupStack::PushL(c);
	c->ConstructL(aObs1, aObs2, aIndex, aPriority);
	CleanupStack::Pop(c);
	return c;
	}

void CN95Camera::ConstructL(MCameraObserver* aObs1, MCameraObserver2* aObs2, TInt aIndex, TInt aPriority)
	{
	iObs1 = aObs1;
	iObs2 = aObs2;
	iIndex = aIndex;
	iPriority = aPriority;
	TInt r = iCh.Open(KService);
	iChOpen = (r == KErrNone);
	LOG("construct index %d channel %d", aIndex, r);
	User::LeaveIfError(r);
	iRx = HBufC8::NewL(KMaxPayload);
	iRxPtr.Set(iRx->Des());
	iCapRx = HBufC8::NewL(KMaxPayload);
	iCapRxPtr.Set(iCapRx->Des());
	r = QueryInfo();
	TInt choice = ConstructChoice(aIndex, r, r == KErrNone ? iHost.iStill : 0);
	if (choice < 0)
		{
		LOG("no camera %d (%d)", aIndex, r);
		User::Leave(KErrNotSupported);
		}
	if (choice > 0)
		{
		FallbackInfo(iHost);
		iNoHost = ETrue;
		}
	FillInfo();
	iReserveAo = new (ELeave) CCamAo(*this, CCamAo::EReserve);
	iPowerAo = new (ELeave) CCamAo(*this, CCamAo::EPowerOn);
	iFrameAo = new (ELeave) CCamAo(*this, CCamAo::EFrame);
	iCaptureAo = new (ELeave) CCamAo(*this, CCamAo::ECapture);
	iRetryAo = new (ELeave) CCamAo(*this, CCamAo::ERetry);
	User::LeaveIfError(iRetryAo->iTimer.CreateLocal());
	}

TInt CN95Camera::QueryInfo()
	{
	TBuf8<4> in;
	in.SetLength(4);
	Put32((TU8*)in.Ptr(), (TU32)iIndex);
	TBuf8<16 + 64 * 8 * 2 + 4> out;
	TInt r = Sync(KOpInfo, in, &out);
	TInfo info;
	if (r == KErrNone)
		r = ParseInfo(out.Ptr(), out.Length(), info);
	if (r == KErrNone)
		iHost = info;
	return r;
	}

void CN95Camera::FillInfo()
	{
	Mem::FillZ(&iInfo, sizeof(iInfo));
	iInfo.iHardwareVersion = TVersion(1, 0, 0);
	iInfo.iSoftwareVersion = TVersion(1, 0, 0);
	iInfo.iOrientation = iHost.iFacing ? TCameraInfo::EOrientationInwards : TCameraInfo::EOrientationOutwards;
	iInfo.iOptionsSupported = TCameraInfo::EViewFinderDirectSupported | TCameraInfo::EViewFinderBitmapsSupported |
		TCameraInfo::EImageCaptureSupported | TCameraInfo::EContrastSupported | TCameraInfo::EBrightnessSupported;
	iInfo.iFlashModesSupported = EFlashNone;
	iInfo.iExposureModesSupported = EExposureAuto;
	iInfo.iWhiteBalanceModesSupported = EWBAuto;
	iInfo.iMinZoomFactor = 0;
	iInfo.iMaxZoomFactor = 0;
	iInfo.iMaxDigitalZoomFactor = 1;
	iInfo.iNumImageSizesSupported = iHost.iStill;
	iInfo.iImageFormatsSupported = EFormatExif | EFormatJpeg | EFormatFbsBitmapColor16M | EFormatFbsBitmapColor64K;
	}

CN95Camera::~CN95Camera()
	{
	StopViewFinder();
	CancelCaptureImage();
	delete iReserveAo; delete iPowerAo; delete iFrameAo; delete iCaptureAo;
	if (iRetryAo)
		{
		iRetryAo->Cancel();
		iRetryAo->iTimer.Close();
		delete iRetryAo;
		}
	delete iRx;
	delete iCapRx;
	delete iCapData;
	if (iChOpen)
		{
		if (iReserved)
			Sync(KOpRelease, KNullDesC8, NULL);
		iCh.Close();
		}
	if (iFbsConnected)
		RFbsSession::Disconnect();
	}

TInt CN95Camera::Sync(TUint32 aOp, const TDesC8& aIn, TDes8* aOut)
	{
	TRequestStatus s;
	TInt id = iCh.Request(aOp, aIn, aOut, s);
	User::WaitForRequest(s);
	return id < 0 ? id : s.Int();
	}

void CN95Camera::Set(TInt aKey, TInt aValue)
	{
	TBuf8<8> in;
	in.SetLength(8);
	Put32((TU8*)in.Ptr(), (TU32)aKey);
	Put32((TU8*)in.Ptr() + 4, (TU32)aValue);
	Sync(KOpSet, in, NULL);
	}

void CN95Camera::Reserve()
	{
	if (iReserveAo->IsActive())
		return;
	if (iNoHost)
		{
		TInt r = QueryInfo();
		if (r != KErrNone || iHost.iStill == 0)
			{
			FallbackInfo(iHost);
			iReserveAo->SelfComplete(KErrHardwareNotAvailable);
			return;
			}
		iNoHost = EFalse;
		FillInfo();
		}
	iResIn.SetLength(4);
	Put32((TU8*)iResIn.Ptr(), (TU32)iIndex);
	TInt id = iCh.Request(KOpReserve, iResIn, NULL, iReserveAo->Status());
	iReserveAo->iId = id > 0 ? id : 0;
	iReserveAo->Go();
	}

void CN95Camera::Release()
	{
	StopViewFinder();
	CancelCaptureImage();
	iReserveAo->Cancel();
	iPowerAo->Cancel();
	if (iReserved)
		Sync(KOpRelease, KNullDesC8, NULL);
	iReserved = iPowered = EFalse;
	}

void CN95Camera::PowerOn()
	{
	if (iPowerAo->IsActive())
		return;
	iPowerAo->SelfComplete(iReserved ? KErrNone : KErrNotReady);
	}

void CN95Camera::PowerOff()
	{
	StopViewFinder();
	CancelCaptureImage();
	iPowerAo->Cancel();
	iPowered = EFalse;
	}

void CN95Camera::Done(CCamAo& aAo, TInt aErr)
	{
	switch (aAo.iKind)
		{
	case CCamAo::EReserve:
		iReserved = (aErr == KErrNone);
		if (iObs2)
			iObs2->HandleEvent(TECAMEvent(KUidECamEventReserveComplete, aErr));
		else if (iObs1)
			iObs1->ReserveComplete(aErr);
		break;
	case CCamAo::EPowerOn:
		iPowered = (aErr == KErrNone);
		if (iObs2)
			iObs2->HandleEvent(TECAMEvent(KUidECamEventPowerOnComplete, aErr));
		else if (iObs1)
			iObs1->PowerOnComplete(aErr);
		break;
	case CCamAo::EFrame:
		FrameDone(aErr);
		break;
	case CCamAo::ERetry:
		if (iVfMode != EVfNone)
			ResumeVf();
		break;
	case CCamAo::ECapture:
		CaptureStep(aErr, EFalse);
		break;
	case CCamAo::ECaptureRead:
		CaptureStep(aErr, ETrue);
		break;
		}
	}

void CN95Camera::StartVfL(TInt aW, TInt aH)
	{
	TBuf8<16> in;
	in.SetLength(16);
	Put32((TU8*)in.Ptr(), (TU32)aW); Put32((TU8*)in.Ptr() + 4, (TU32)aH);
	Put32((TU8*)in.Ptr() + 8, KVfRgb565); Put32((TU8*)in.Ptr() + 12, KVfFps);
	TBuf8<16> out;
	TInt r = Sync(KOpVfStart, in, &out);
	User::LeaveIfError(r);
	if (out.Length() < 16)
		User::Leave(KErrCorrupt);
	iVfW = (TInt)Get32(out.Ptr()); iVfH = (TInt)Get32(out.Ptr() + 4); iVfStride = (TInt)Get32(out.Ptr() + 8);
	iVfAfter = 0;
	iFrames = 0;
	}

void CN95Camera::StartViewFinderDirectL(RWsSession& aWs, CWsScreenDevice& aDevice, RWindowBase& aWindow, TRect& aScreenRect)
	{
	if (iVfMode != EVfNone)
		User::Leave(KErrInUse);
	if (!iReserved)
		User::Leave(KErrNotReady);
	TInt pick = PickVfSize(iHost, aScreenRect.Width() > 0 ? aScreenRect.Width() : 320,
		aScreenRect.Height() > 0 ? aScreenRect.Height() : 240);
	if (pick < 0)
		User::Leave(KErrNotReady);
	TInt w = iHost.iVfSize[pick].iW, h = iHost.iVfSize[pick].iH;
	if (!RFbsSession::GetSession())
		{
		User::LeaveIfError(RFbsSession::Connect());
		iFbsConnected = ETrue;
		}
	iVfBitmap = new (ELeave) CFbsBitmap;
	TInt r = iVfBitmap->Create(TSize(w, h), EColor64K);
	if (r == KErrNone)
		TRAP(r, StartVfL(w, h));
	if (r != KErrNone)
		{
		delete iVfBitmap;
		iVfBitmap = NULL;
		User::Leave(r);
		}
	iWs = &aWs;
	iDevice = &aDevice;
	iWindow = static_cast<RDrawableWindow*>(&aWindow);
	iScreenRect = aScreenRect;
	iVfMode = EVfDirect;
	RequestFrame(0);
	}

void CN95Camera::StartViewFinderBitmapsL(TSize& aSize)
	{
	if (iVfMode != EVfNone)
		User::Leave(KErrInUse);
	if (!iReserved)
		User::Leave(KErrNotReady);
	TInt pick = PickVfSize(iHost, aSize.iWidth, aSize.iHeight);
	if (pick < 0)
		User::Leave(KErrNotReady);
	TInt w = iHost.iVfSize[pick].iW, h = iHost.iVfSize[pick].iH;
	if (!RFbsSession::GetSession())
		{
		User::LeaveIfError(RFbsSession::Connect());
		iFbsConnected = ETrue;
		}
	iVfBitmap = new (ELeave) CFbsBitmap;
	TInt r = iVfBitmap->Create(TSize(w, h), EColor64K);
	if (r == KErrNone)
		TRAP(r, StartVfL(w, h));
	if (r != KErrNone)
		{
		delete iVfBitmap;
		iVfBitmap = NULL;
		User::Leave(r);
		}
	aSize = TSize(w, h);
	iVfMode = EVfBitmaps;
	RequestFrame(0);
	}

void CN95Camera::RequestFrame(TUint32 aOffset)
	{
	iReqIn.SetLength(8);
	Put32((TU8*)iReqIn.Ptr(), iVfAfter);
	Put32((TU8*)iReqIn.Ptr() + 4, aOffset);
	iRxPtr.Zero();
	TInt id = iCh.Request(KOpVfFrame, iReqIn, &iRxPtr, iFrameAo->Status());
	iFrameAo->iId = id > 0 ? id : 0;
	iFrameAo->Go();
	}

void CN95Camera::FrameDone(TInt aErr)
	{
	if (iVfMode == EVfNone)
		return;
	TFrameChunk c;
	if (aErr == KErrNone)
		aErr = ParseFrameChunk(iRx->Ptr(), iRx->Length(), c);
	if (aErr != KErrNone)
		{
		if (aErr == KErrCancel)
			return;
		iVfLastErr = aErr;
		iVfLost = (aErr == KErrNotReady);
		iRetryAo->iTimer.After(iRetryAo->Status(), KFrameRetryUs);
		iRetryAo->Go();
		return;
		}
	if (iVfBitmap && (iVfMode == EVfDirect || !iBitmapHeld))
		{
		iVfBitmap->LockHeap();
		TU8* dst = (TU8*)iVfBitmap->DataAddress();
		TInt dstStride = CFbsBitmap::ScanLineLength(iVfW, EColor64K);
		CopyChunk(dst, dstStride, iVfStride, iVfH, c.iOffset, c.iData, c.iLen);
		iVfBitmap->UnlockHeap();
		}
	TUint32 next = c.iOffset + (TUint32)c.iLen;
	if (next < c.iTotal && c.iLen > 0)
		{
		RequestFrame(next);
		return;
		}
	iVfAfter = c.iSeq;
	FrameComplete();
	if (iVfMode != EVfNone && !iFrameAo->IsActive())
		RequestFrame(0);
	}

void CN95Camera::ResumeVf()
	{
	if (iVfLost)
		{
		TBuf8<4> in;
		in.SetLength(4);
		Put32((TU8*)in.Ptr(), (TU32)iIndex);
		TInt r = Sync(KOpReserve, in, NULL);
		if (r == KErrNone)
			TRAP(r, StartVfL(iVfW, iVfH));
		if (r != KErrNone)
			{
			iRetryAo->iTimer.After(iRetryAo->Status(), KFrameRetryUs);
			iRetryAo->Go();
			return;
			}
		iVfLost = EFalse;
		}
	RequestFrame(0);
	}

void CN95Camera::BlitDirect()
	{
	if (!iDevice || !iWindow || !iVfBitmap)
		return;
	CWindowGc* gc = NULL;
	if (iDevice->CreateContext(gc) != KErrNone || !gc)
		return;
	gc->Activate(*iWindow);
	TRect dest = iScreenRect;
	if (dest.IsEmpty())
		dest = TRect(iWindow->Size());
	gc->DrawBitmap(dest, iVfBitmap);
	gc->Deactivate();
	delete gc;
	if (iWs)
		iWs->Flush();
	}

void CN95Camera::FrameComplete()
	{
	if (++iFrames == 1 || iFrames % 300 == 0)
		LOG("viewfinder frame %d", iFrames);
	if (iVfMode == EVfDirect)
		{
		BlitDirect();
		return;
		}
	if (iBitmapHeld)
		return;
	if (iObs1)
		iObs1->ViewFinderFrameReady(*iVfBitmap);
	}

void CN95Camera::StopViewFinder()
	{
	if (iVfMode == EVfNone)
		return;
	iVfMode = EVfNone;
	if (iFrameAo)
		iFrameAo->Cancel();
	if (iRetryAo)
		iRetryAo->Cancel();
	Sync(KOpVfStop, KNullDesC8, NULL);
	delete iVfBitmap;
	iVfBitmap = NULL;
	iWindow = NULL;
	iDevice = NULL;
	iWs = NULL;
	}

void CN95Camera::EnumerateCaptureSizes(TSize& aSize, TInt aSizeIndex, TFormat aFormat) const
	{
	if (aSizeIndex < 0 || aSizeIndex >= iHost.iStill || !(aFormat & iInfo.iImageFormatsSupported))
		{
		aSize = TSize(0, 0);
		return;
		}
	aSize = TSize(iHost.iStillSize[aSizeIndex].iW, iHost.iStillSize[aSizeIndex].iH);
	}

void CN95Camera::PrepareImageCaptureL(TFormat aFormat, TInt aSizeIndex)
	{
	if (aSizeIndex < 0 || aSizeIndex >= iHost.iStill || !(aFormat & iInfo.iImageFormatsSupported))
		User::Leave(KErrNotSupported);
	iCapFormat = aFormat;
	iCapSize = aSizeIndex;
	iCapPrepared = ETrue;
	}

void CN95Camera::CaptureImage()
	{
	if (iCaptureAo->IsActive())
		return;
	if (!iCapPrepared || !iReserved)
		{
		iCaptureAo->iKind = CCamAo::ECapture;
		iCaptureAo->SelfComplete(KErrNotReady);
		return;
		}
	iCapW = iHost.iStillSize[iCapSize].iW;
	iCapH = iHost.iStillSize[iCapSize].iH;
	TBool jpeg = (iCapFormat == EFormatExif || iCapFormat == EFormatJpeg);
	iCapIn.SetLength(16);
	Put32((TU8*)iCapIn.Ptr(), (TU32)iCapW); Put32((TU8*)iCapIn.Ptr() + 4, (TU32)iCapH);
	Put32((TU8*)iCapIn.Ptr() + 8, jpeg ? KCapJpeg : KCapXrgb8888);
	Put32((TU8*)iCapIn.Ptr() + 12, (TU32)iJpegQuality);
	iCapRxPtr.Zero();
	iCaptureAo->iKind = CCamAo::ECapture;
	TInt id = iCh.Request(KOpCapture, iCapIn, &iCapRxPtr, iCaptureAo->Status());
	iCaptureAo->iId = id > 0 ? id : 0;
	iCaptureAo->Go();
	}

void CN95Camera::CaptureStep(TInt aErr, TBool aRead)
	{
	if (aErr != KErrNone)
		{
		CaptureFinished(aErr);
		return;
		}
	if (!aRead)
		{
		if (iCapRx->Length() < 12)
			{
			CaptureFinished(KErrCorrupt);
			return;
			}
		iCapTotal = (TInt)Get32(iCapRx->Ptr());
		delete iCapData;
		iCapData = HBufC8::New(iCapTotal);
		if (!iCapData)
			{
			CaptureFinished(KErrNoMemory);
			return;
			}
		}
	else
		{
		TPtr8 d = iCapData->Des();
		if (d.Length() + iCapRx->Length() > iCapTotal)
			{
			CaptureFinished(KErrCorrupt);
			return;
			}
		d.Append(*iCapRx);
		if (d.Length() == iCapTotal || iCapRx->Length() == 0)
			{
			CaptureFinished(d.Length() == iCapTotal ? KErrNone : KErrCorrupt);
			return;
			}
		}
	iCapIn.SetLength(4);
	Put32((TU8*)iCapIn.Ptr(), (TU32)iCapData->Length());
	iCapRxPtr.Zero();
	iCaptureAo->iKind = CCamAo::ECaptureRead;
	TInt id = iCh.Request(KOpCaptureRead, iCapIn, &iCapRxPtr, iCaptureAo->Status());
	iCaptureAo->iId = id > 0 ? id : 0;
	iCaptureAo->Go();
	}

void CN95Camera::CaptureFinished(TInt aErr)
	{
	HBufC8* data = aErr == KErrNone ? iCapData : NULL;
	if (aErr != KErrNone)
		delete iCapData;
	iCapData = NULL;
	if (iObs1)
		iObs1->ImageReady(NULL, data, aErr);
	else
		delete data;
	}

void CN95Camera::CancelCaptureImage()
	{
	if (iCaptureAo)
		iCaptureAo->Cancel();
	delete iCapData;
	iCapData = NULL;
	}

EXPORT_C TInt CCamera::CamerasAvailable()
	{
	RHostBridgeChannel ch;
	TInt n = 0, err = KErrNotReady;
	if (ch.Open(KService) == KErrNone)
		{
		TBuf8<4> in;
		in.SetLength(4);
		Put32((TU8*)in.Ptr(), 0);
		TBuf8<32> out;
		TRequestStatus s;
		TInt id = ch.Request(KOpInfo, in, &out, s);
		User::WaitForRequest(s);
		if (id > 0 && out.Length() >= 4)
			n = (TInt)Get32(out.Ptr());
		ch.Close();
		err = id > 0 ? s.Int() : id;
		}
	return ReportedCameras(err, n);
	}

EXPORT_C CCamera* CCamera::NewL(MCameraObserver& aObserver, TInt aCameraIndex)
	{
	return CN95Camera::NewL(&aObserver, NULL, aCameraIndex, 0);
	}

EXPORT_C CCamera* CCamera::NewL(MCameraObserver2& aObserver, TInt aCameraIndex, TInt aPriority)
	{
	return CN95Camera::NewL(NULL, &aObserver, aCameraIndex, aPriority);
	}

EXPORT_C CCamera* CCamera::NewDuplicateL(MCameraObserver&, TInt)
	{
	User::Leave(KErrNotSupported);
	return NULL;
	}

EXPORT_C CCamera* CCamera::NewDuplicateL(MCameraObserver2&, TInt)
	{
	User::Leave(KErrNotSupported);
	return NULL;
	}

EXPORT_C TECAMEvent::TECAMEvent(TUid aEventType, TInt aErrorCode)
	{
	iEventType = aEventType;
	iErrorCode = aErrorCode;
	}

EXPORT_C TECAMEvent::TECAMEvent()
	{
	iEventType = TUid::Null();
	iErrorCode = 0;
	}
