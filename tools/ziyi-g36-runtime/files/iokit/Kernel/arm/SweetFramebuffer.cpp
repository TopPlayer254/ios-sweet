/*
 * Built-in IOMobileFramebuffer for SWEET: the ABL's continuous-splash
 * framebuffer (1080x2400 a8r8g8b8 in RAM, the panel scans it out by
 * itself) as the main display, driven by CoreAnimation's CPU renderer.
 *
 * IOMobileFramebuffer.framework (iOS 16.7) counts /arm-io children with
 * device_type "display-subsystem", waits for that many services matching
 * IOServiceMatching("IOMobileFramebuffer"), opens each with type 0 and
 * reads canvas-width/canvas-height from the service's provider. The class
 * here (AppleCLCD, an IOMobileFramebuffer) matches the /arm-io/disp0 nub.
 *
 * User client selectors used by CoreAnimation:
 *   3  GetLayerDefaultSurface [layer, ?] -> [IOSurface port name]
 *   4  SwapBegin -> [swap id]
 *   5  SwapEnd, struct 0x46c: +0x50 swap id, +0x54 IOSurface id per layer
 *      (4 layers), +0x64 rect a / +0xc4 rect b per layer (int x,y,w,h),
 *      +0x104 enabled layer mask
 *   6  SwapWait, 7 GetID, 8 GetDisplaySize -> [w, h],
 *   12 RequestPowerChange [state]: 0 = display off (backboardd, power
 *      button / auto-lock), else on. Off fades the panel out over a few
 *      vsyncs (halving each pixel) and keeps it black until on again;
 *      the panel itself stays powered (AMOLED black pixels are off).
 *   18 IsMainDisplay,
 *   28 GetDotPitch, 72 Enable/DisableNotifications [func, refcon, type, 0]
 * Everything else is accepted and logged once.
 *
 * SwapEnd copies the enabled layers' surfaces into the panel memory (no
 * scaling, CPU copy). Vsync (notification type 5) is a 60 Hz timer that
 * sends (count, mach_absolute_time, 0) as 32-bit halves to clients that
 * enabled it, through the port they registered (IOConnectSetNotificationPort).
 *
 * The panel memory itself is published as an IOSurface and returned as the
 * default framebuffer surface. The kernel text console keeps drawing over
 * the GUI by default: boot-arg sweetfb_noconsole=1 stops drawing it from
 * the first swap on (it still reaches the persistent log; panics draw).
 */
#include "SweetSurface.h"
#include "../ZiyiGPUHud.h"
#include <pexpert/arm64/ziyi_log_strip.h>
#include <pexpert/arm64/ziyi_u12_ui.h>
#include <pexpert/arm64/ziyi_u14_timing.h>

extern "C" int sweet_console_muted;     /* osfmk/console/serial_console.c */

#if defined(SWEET)
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOKitKeys.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/system.h>
#include <pexpert/pexpert.h>
#include <kern/clock.h>
#include <sys/proc.h>

enum {
	kSweetFBGetLayerDefaultSurface  = 3,
	kSweetFBSwapBegin               = 4,
	kSweetFBSwapEnd                 = 5,
	kSweetFBSwapWait                = 6,
	kSweetFBGetID                   = 7,
	kSweetFBGetDisplaySize          = 8,
	kSweetFBRequestPowerChange      = 12,
	kSweetFBIsMainDisplay           = 18,
	kSweetFBGetDotPitch             = 28,
	kSweetFBNotifications           = 72,
};

#define SWEET_FB_SWAP_REC_SIZE          0x46c
#define SWEET_FB_LAYERS                 4
#define SWEET_FB_NOTIFY_TYPES           8
#define SWEET_FB_NOTIFY_VSYNC           5
#define SWEET_FB_VSYNC_US               16667
#define SWEET_FB_DOT_PITCH              458     /* ppi, as the iPhone X panel */
/*
 * The iOS userland only has status bar / layout data for real iPhone
 * screens (UIKit: "No status bar visual provider for screen", the red
 * rdar://45025538 bar for 360x800 points). The display is therefore
 * presented as the iPhone X panel, 1125x2436 (375x812 points @3x), and the
 * centered 1080x2400 part of it is shown on the 1080x2400 panel.
 * Boot-arg sweetfb_native=1 presents the real panel size instead.
 */
#define SWEET_FB_LOGICAL_W              1125
#define SWEET_FB_LOGICAL_H              2436
#define SWEET_FB_FORMAT_BGRA            0x42475241

class IOMobileFramebuffer : public IOService {
	OSDeclareDefaultStructors(IOMobileFramebuffer);
};

OSDefineMetaClassAndStructors(IOMobileFramebuffer, IOService);

class IOMobileFramebufferUserClient;

class AppleCLCD : public IOMobileFramebuffer {
	OSDeclareDefaultStructors(AppleCLCD);

	IOWorkLoop         *fWorkLoop;
	IOTimerEventSource *fVsync;
	uint64_t            fVsyncCount;
    uint64_t fVsyncNext,fVsyncPeriod,fPendingAt,fStatsStart,fStatsFrames,fStatsRenderTotal,fStatsRenderMax,fStatsQueueMax;

    bool fHudEnabled;
    struct zgh_clock fHudPaintClock,fHudPublishClock;
    uint64_t fHudStartNs,fHudFrames,fHudCopyTotal,fHudCopyMax,fHudQueueMax;
	static void vsyncFired(OSObject *owner, IOTimerEventSource *sender);
    void armVsync(IOTimerEventSource *sender);

public:
	uint64_t      fPhys;
	uint32_t      fWidth, fHeight, fRowBytes;
	uint32_t      fLogicalW, fLogicalH;     /* size reported to userland */
	int32_t       fOffX, fOffY;             /* logical origin of the panel */
	uintptr_t     fPixels;          /* kernel mapping of the panel memory */
	IOMemoryMap  *fMap;
	SweetSurface *fSurface;         /* the panel memory as an IOSurface */
	IOLock       *fLock;            /* swaps and client list */
	OSArray      *fClients;
	uint32_t      fSwapID;
	bool          fConsolePaused;
	uint8_t       fPending[SWEET_FB_SWAP_REC_SIZE];     /* latest swap, not yet shown */
	bool          fDirty;
	uint32_t      fFitCanvas, fBlendPlanes;
	uint32_t      fLogStripPixels;
	uint32_t      fFlushTicks;    /* vsync ticks between panel copies */
	bool          fPowerOff;      /* RequestPowerChange(0) */
	uint32_t      fFadeStep;      /* fade-out steps done while off */

	bool start(IOService *provider) APPLE_KEXT_OVERRIDE;
	void addClient(IOMobileFramebufferUserClient *client);
	void removeClient(IOMobileFramebufferUserClient *client);
	void swap(const uint8_t *rec);
	void present(const uint8_t *rec);
};

OSDefineMetaClassAndStructors(AppleCLCD, IOMobileFramebuffer);

class IOMobileFramebufferUserClient : public IOUserClient {
	OSDeclareDefaultStructors(IOMobileFramebufferUserClient);

public:
	AppleCLCD          *fFB;
	task_t              fTask;
	mach_port_t         fPort;
	io_user_reference_t fFunc[SWEET_FB_NOTIFY_TYPES];
	io_user_reference_t fRefcon[SWEET_FB_NOTIFY_TYPES];

	bool initWithTask(task_t owningTask, void *securityID, UInt32 type) APPLE_KEXT_OVERRIDE;
	bool start(IOService *provider) APPLE_KEXT_OVERRIDE;
	IOReturn clientClose(void) APPLE_KEXT_OVERRIDE;
	IOReturn registerNotificationPort(mach_port_t port, UInt32 type,
	    io_user_reference_t refCon) APPLE_KEXT_OVERRIDE;
	IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
	    IOExternalMethodDispatch *dispatch, OSObject *target,
	    void *reference) APPLE_KEXT_OVERRIDE;
	void notify(uint32_t type, const uint64_t *values, uint32_t count);
};

OSDefineMetaClassAndStructors(IOMobileFramebufferUserClient, IOUserClient);

bool
AppleCLCD::start(IOService *provider)
{
	PE_Video video;

	if (!IOService::start(provider)) {
		return false;
	}
	PE_current_console(&video);
	fPhys = video.v_baseAddr;
	fWidth = (uint32_t)video.v_width;
	fHeight = (uint32_t)video.v_height;
	fRowBytes = (uint32_t)video.v_rowBytes;
    fFitCanvas=1;fBlendPlanes=0;
    PE_parse_boot_argn("ziyi_fb_fit",&fFitCanvas,sizeof(fFitCanvas));
    PE_parse_boot_argn("ziyi_fb_blend",&fBlendPlanes,sizeof(fBlendPlanes));
    uint32_t strip_rows=0;
    PE_parse_boot_argn("ziyi_log_rows",&strip_rows,sizeof(strip_rows));
    fLogStripPixels=zs_strip_pixels(strip_rows,fPhys,fWidth,fHeight,fRowBytes);
    uint32_t hud_assets=0;
    PE_parse_boot_argn("ziyi_assets",&hud_assets,sizeof(hud_assets));
    fHudEnabled=hud_assets==1&&zgh_geometry(fWidth,fHeight,fRowBytes,fLogStripPixels);
    fHudPaintClock.last=fHudPublishClock.last=0;
    fHudPaintClock.started=fHudPublishClock.started=0;
    fHudFrames=fHudCopyTotal=fHudCopyMax=fHudQueueMax=0;
    fHudStartNs=0;
    if(fLogStripPixels)IOLog("ZIYI U11 LOG strip rows=%u pixels=%u top=%u\n",strip_rows,fLogStripPixels,fHeight-fLogStripPixels);
	if (fPhys == 0 || fWidth == 0 || fHeight == 0 || fRowBytes < fWidth * 4) {
		IOLog("SWEET FB: no boot framebuffer\n");
		return false;
	}
	int native = 0;
	PE_parse_boot_argn("sweetfb_native", &native, sizeof(native));
	fLogicalW = fWidth;
	fLogicalH = fHeight;
	if (!native && fWidth <= SWEET_FB_LOGICAL_W && fHeight <= SWEET_FB_LOGICAL_H) {
		fLogicalW = SWEET_FB_LOGICAL_W;
		fLogicalH = SWEET_FB_LOGICAL_H;
	}
	fOffX = (int32_t)(fLogicalW - fWidth) / 2;
	fOffY = (int32_t)(fLogicalH - fHeight) / 2;
	fLock = IOLockAlloc();
	fClients = OSArray::withCapacity(4);
	fSurface = sweet_surface_create_physical(fPhys, fWidth, fHeight, fRowBytes, SWEET_FB_FORMAT_BGRA);
	fPixels = fSurface != NULL ? fSurface->kernelAddress() : 0;
	fWorkLoop = IOWorkLoop::workLoop();
	if (fLock == NULL || fClients == NULL || fPixels == 0 || fWorkLoop == NULL) {
		IOLog("SWEET FB: setup failed\n");
		OSSafeReleaseNULL(fSurface);    /* stays published: also held by the table */
		OSSafeReleaseNULL(fWorkLoop);
		return false;
	}
	fVsync = IOTimerEventSource::timerEventSource(this, &AppleCLCD::vsyncFired);
	if (fVsync == NULL || fWorkLoop->addEventSource(fVsync) != kIOReturnSuccess) {
		IOLog("SWEET FB: no vsync timer\n");
		return false;
	}
	uint32_t hz = 0;
	PE_parse_boot_argn("sweetfb_hz", &hz, sizeof(hz));
	fFlushTicks = (hz == 0 || hz >= 60) ? 1 : 60 / hz;
	clock_interval_to_absolutetime_interval(SWEET_FB_VSYNC_US,NSEC_PER_USEC,&fVsyncPeriod);
    fVsyncCount=0;fPendingAt=0;fStatsFrames=fStatsRenderTotal=fStatsRenderMax=fStatsQueueMax=0;
    fStatsStart=mach_absolute_time();fVsyncNext=fStatsStart+fVsyncPeriod;
    absolutetime_to_nanoseconds(fStatsStart,&fHudStartNs);
    if(fHudEnabled)ziyi_gpu_diag_frame(UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX);
    fVsync->wakeAtTime(fVsyncNext);

	setProperty(kIOUserClientClassKey, "IOMobileFramebufferUserClient");
	setProperty("external", false);
	setProperty("DisplayPipePlaneBaseAlignment", 64ULL, 32);
	registerService();
	IOLog("SWEET FB: AppleCLCD %ux%u stride %u at 0x%llx, default surface %u, presented as %ux%u\n",
	    fWidth, fHeight, fRowBytes, fPhys, fSurface->id, fLogicalW, fLogicalH);
	return true;
}

void
AppleCLCD::armVsync(IOTimerEventSource *sender)
{
 fVsyncNext=zv_next_deadline(fVsyncNext,mach_absolute_time(),fVsyncPeriod);
 if(fVsyncNext)sender->wakeAtTime(fVsyncNext);
 else sender->setTimeoutUS(SWEET_FB_VSYNC_US);
}

void
AppleCLCD::vsyncFired(OSObject *owner,IOTimerEventSource *sender)
{
 AppleCLCD *fb=(AppleCLCD *)owner;
 uint64_t now=mach_absolute_time(),count=++fb->fVsyncCount;
 uint64_t values[6]={(uint32_t)count,(uint32_t)(count>>32),
  (uint32_t)now,(uint32_t)(now>>32),0,0};
 uint8_t rec[SWEET_FB_SWAP_REC_SIZE];bool have=false;uint64_t queued=0;
 IOLockLock(fb->fLock);
 for(unsigned i=0;i<fb->fClients->getCount();i++) {
  IOMobileFramebufferUserClient *client=(IOMobileFramebufferUserClient *)fb->fClients->getObject(i);
  client->notify(SWEET_FB_NOTIFY_VSYNC,values,6);
 }
 if(fb->fPowerOff) {
  uint32_t step=fb->fFadeStep;if(step<=6)fb->fFadeStep=step+1;
  IOLockUnlock(fb->fLock);
  if(step<=6)for(uint32_t y=0;y<fb->fHeight;y++) {
   volatile uint32_t *row=(volatile uint32_t *)(fb->fPixels+(uint64_t)y*fb->fRowBytes);
   for(uint32_t x=0;x<fb->fWidth;x++)row[x]=step<6?(row[x]>>1)&0x7f7f7f7f:0;
  }
  fb->armVsync(sender);return;
 }
 if(fb->fDirty&&(count%fb->fFlushTicks)==0) {
  memcpy(rec,fb->fPending,sizeof(rec));queued=fb->fPendingAt;
  fb->fDirty=false;have=true;
 }
 IOLockUnlock(fb->fLock);
 if(have) {
  uint64_t begin=mach_absolute_time(),ns=0;
  if(queued&&begin>=queued) {
   absolutetime_to_nanoseconds(begin-queued,&ns);
   if(ns>fb->fStatsQueueMax)fb->fStatsQueueMax=ns;
   if(fb->fHudEnabled&&ns>fb->fHudQueueMax)fb->fHudQueueMax=ns;
  }
  fb->present(rec);
  absolutetime_to_nanoseconds(mach_absolute_time()-begin,&ns);
  fb->fStatsFrames++;fb->fStatsRenderTotal+=ns;
  if(ns>fb->fStatsRenderMax)fb->fStatsRenderMax=ns;
  if(fb->fHudEnabled) {
   if(fb->fHudFrames<UINT64_MAX)fb->fHudFrames++;
   fb->fHudCopyTotal=ns>UINT64_MAX-fb->fHudCopyTotal?UINT64_MAX:fb->fHudCopyTotal+ns;
   if(ns>fb->fHudCopyMax)fb->fHudCopyMax=ns;
  }
 }
 /* Timer-owned CPU diagnostics: outside fLock, survives userspace inactivity.
  * The power-off branch returns above, so the HUD never relights a dark panel. */
 if(fb->fHudEnabled) {
  uint64_t hud_ns=0;absolutetime_to_nanoseconds(mach_absolute_time(),&hud_ns);
  if(hud_ns<fb->fHudStartNs) {
   fb->fHudStartNs=hud_ns;fb->fHudFrames=fb->fHudCopyTotal=fb->fHudCopyMax=fb->fHudQueueMax=0;
   ziyi_gpu_diag_frame(UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX);
  } else if(hud_ns-fb->fHudStartNs>=1000000000ULL) {
   uint64_t span=hud_ns-fb->fHudStartNs;
   uint64_t frames=fb->fHudFrames;
   uint64_t fps=frames>UINT64_MAX/1000000000000ULL?UINT64_MAX:frames*1000000000000ULL/span;
   uint64_t avg=frames?fb->fHudCopyTotal/frames/1000:0;
   uint64_t maximum=fb->fHudCopyMax/1000,queue=fb->fHudQueueMax/1000;
   ziyi_gpu_diag_frame((uint32_t)(fps>=UINT32_MAX?UINT32_MAX-1:fps),
    (uint32_t)(avg>=UINT32_MAX?UINT32_MAX-1:avg),
    (uint32_t)(maximum>=UINT32_MAX?UINT32_MAX-1:maximum),
    (uint32_t)(queue>=UINT32_MAX?UINT32_MAX-1:queue));
   fb->fHudStartNs=hud_ns;fb->fHudFrames=fb->fHudCopyTotal=fb->fHudCopyMax=fb->fHudQueueMax=0;
  }
  if(zgh_due(&fb->fHudPaintClock,hud_ns,500000000ULL)) {
   struct gpd_status snapshot;ziyi_gpu_diag_snapshot(&snapshot);
   absolutetime_to_nanoseconds(mach_absolute_time(),&hud_ns);
   zgh_paint((volatile uint32_t *)fb->fPixels,(size_t)fb->fHeight*fb->fRowBytes,
    fb->fWidth,fb->fHeight,fb->fRowBytes,fb->fLogStripPixels,&snapshot,hud_ns);
  }
  if(zgh_due(&fb->fHudPublishClock,hud_ns,1000000000ULL))ziyi_gpu_diag_publish_snapshot();
 }
 uint64_t elapsed=0;absolutetime_to_nanoseconds(mach_absolute_time()-fb->fStatsStart,&elapsed);
 if(elapsed>=5000000000ULL) {
  uint64_t frames=fb->fStatsFrames;
  uint64_t fps=frames*1000000000000ULL/elapsed;
  uint64_t avg=frames?fb->fStatsRenderTotal/(frames*1000):0;
  fb->setProperty("ZIYI-frame-fps-milli",fps,64);
  fb->setProperty("ZIYI-frame-copy-us-avg",avg,64);
  fb->setProperty("ZIYI-frame-copy-us-max",fb->fStatsRenderMax/1000,64);
  fb->setProperty("ZIYI-frame-queue-us-max",fb->fStatsQueueMax/1000,64);
  IOLog("ZIYI U14 FB window-ms=%llu frames=%llu fps-milli=%llu copy-us-avg=%llu copy-us-max=%llu queue-us-max=%llu\n",
   elapsed/1000000,frames,fps,avg,fb->fStatsRenderMax/1000,fb->fStatsQueueMax/1000);
  fb->fStatsStart=mach_absolute_time();fb->fStatsFrames=0;
  fb->fStatsRenderTotal=fb->fStatsRenderMax=fb->fStatsQueueMax=0;
 }
 fb->armVsync(sender);
}

void
AppleCLCD::addClient(IOMobileFramebufferUserClient *client)
{
	IOLockLock(fLock);
	fClients->setObject(client);
	IOLockUnlock(fLock);
}

void
AppleCLCD::removeClient(IOMobileFramebufferUserClient *client)
{
	IOLockLock(fLock);
	unsigned int i = fClients->getNextIndexOfObject(client, 0);
	if (i != (unsigned int)-1) {
		fClients->removeObject(i);
	}
	IOLockUnlock(fLock);
}

static uint32_t
get32(const uint8_t *p, uint32_t off)
{
	uint32_t v;
	memcpy(&v, p + off, 4);
	return v;
}

static uint32_t sweet_fb_swaps_logged;
static uint64_t sweet_fb_swap_count;

/* Copy each enabled layer's surface into the panel memory (no scaling). */
/*
 * A swap only records the frame: copying 10 MB into the panel on every
 * swap (backboardd presents at 60 Hz) took the whole CPU. The vsync timer
 * shows the latest frame every fFlushTicks ticks (boot-arg sweetfb_hz,
 * default 10 Hz).
 */
void
AppleCLCD::swap(const uint8_t *rec)
{
	IOLockLock(fLock);
	memcpy(fPending, rec, SWEET_FB_SWAP_REC_SIZE);
    fPendingAt=mach_absolute_time();
	fDirty = true;
	IOLockUnlock(fLock);
	if ((++sweet_fb_swap_count % 1000) == 0) {
		IOLog("SWEET FB: %llu swaps\n", sweet_fb_swap_count);
	}
}

void
AppleCLCD::present(const uint8_t *rec)
{
 uint32_t mask=get32(rec,0x104);
 if(!fConsolePaused) {
  int quiet=0;fConsolePaused=true;
  if(PE_parse_boot_argn("sweetfb_noconsole",&quiet,sizeof(quiet))&&quiet)sweet_console_muted=1;
 }
 struct zui_target target={(uint8_t *)fPixels,(uint64_t)fRowBytes*fHeight,
  fWidth,fHeight-fLogStripPixels,fRowBytes};
 for(uint32_t layer=0;layer<SWEET_FB_LAYERS;layer++) {
  uint32_t id=get32(rec,0x54+4*layer);
  if(!(mask&(1u<<layer))||!id)continue;
  SweetSurface *s=sweet_surface_copy(id);
  if(!s||s==fSurface){OSSafeReleaseNULL(s);continue;}
  const uint8_t *a=rec+0x64+16*layer,*b=rec+0xc4+16*layer;
  struct zui_rect sr={(int32_t)get32(a,0),(int32_t)get32(a,4),(int32_t)get32(a,8),(int32_t)get32(a,12)};
  struct zui_rect dr={(int32_t)get32(b,0),(int32_t)get32(b,4),(int32_t)get32(b,8),(int32_t)get32(b,12)};
  if(dr.w<=0||dr.h<=0){dr.w=(int32_t)s->width;dr.h=(int32_t)s->height;}
  if(sr.w<=0||sr.h<=0){sr.w=dr.w;sr.h=dr.h;}
  if(fFitCanvas) {
   int64_t right=(int64_t)dr.x+dr.w,bottom=(int64_t)dr.y+dr.h;
   int64_t x=(int64_t)dr.x*fWidth/fLogicalW,y=(int64_t)dr.y*fHeight/fLogicalH;
   right=right*fWidth/fLogicalW;bottom=bottom*fHeight/fLogicalH;
   dr=(struct zui_rect){(int32_t)x,(int32_t)y,(int32_t)(right-x),(int32_t)(bottom-y)};
  }else {dr.x-=fOffX;dr.y-=fOffY;}
  struct zui_image source={(const uint8_t *)s->kernelAddress(),
   s->memory?s->memory->getLength():0,s->offset,s->width,s->height,s->bytesPerRow,s->pixelFormat};
  struct zui_plan plan;
  int error=(s->bytesPerElement!=4||s->elementWidth!=1||s->elementHeight!=1)?6:
   zui_prepare(&source,&target,sr,dr,&plan);
  /* Bounded metadata only; no image contents or per-frame print flood. */
  if(sweet_fb_swaps_logged<64) {
   sweet_fb_swaps_logged++;
   IOLog("ZIYI U12 FB layer=%u mask=%x fmt=%x size=%ux%u stride=%u result=%d\n",
    layer,mask,s->pixelFormat,s->width,s->height,s->bytesPerRow,error);
   IOLog("ZIYI U12 FB src=%d,%d,%d,%d dst=%d,%d,%d,%d fit=%u blend=%u\n",
    sr.x,sr.y,sr.w,sr.h,dr.x,dr.y,dr.w,dr.h,fFitCanvas,fBlendPlanes);
  }
  if(!error)zui_render(&source,&target,&plan,(fBlendPlanes&&layer)?1:0);
  s->release();
 }
}

bool
IOMobileFramebufferUserClient::initWithTask(task_t owningTask, void *securityID, UInt32 type)
{
	if (!IOUserClient::initWithTask(owningTask, securityID, type)) {
		return false;
	}
	fTask = owningTask;
	return true;
}

bool
IOMobileFramebufferUserClient::start(IOService *provider)
{
	fFB = OSDynamicCast(AppleCLCD, provider);
	if (fFB == NULL || !IOUserClient::start(provider)) {
		return false;
	}
	fFB->addClient(this);
	return true;
}

IOReturn
IOMobileFramebufferUserClient::clientClose(void)
{
	if (fFB != NULL) {
		fFB->removeClient(this);
		IOLockLock(fFB->fLock);
		mach_port_t old = fPort;
		fPort = MACH_PORT_NULL;
		IOLockUnlock(fFB->fLock);
		if (old != MACH_PORT_NULL) {
			releaseNotificationPort(old);
		}
	}
	terminate();
	return kIOReturnSuccess;
}

IOReturn
IOMobileFramebufferUserClient::registerNotificationPort(mach_port_t port, __unused UInt32 type,
    __unused io_user_reference_t refCon)
{
	mach_port_t old;
	IOLockLock(fFB->fLock);
	old = fPort;
	fPort = port;
	IOLockUnlock(fFB->fLock);
	if (old != MACH_PORT_NULL) {
		releaseNotificationPort(old);
	}
	return kIOReturnSuccess;
}

/* Called with the framebuffer lock held. */
void
IOMobileFramebufferUserClient::notify(uint32_t type, const uint64_t *values, uint32_t count)
{
	OSAsyncReference64 ref;

	if (type >= SWEET_FB_NOTIFY_TYPES || fFunc[type] == 0 || fPort == MACH_PORT_NULL) {
		return;
	}
	bzero(ref, sizeof(ref));
	setAsyncReference64(ref, fPort, (mach_vm_address_t)fFunc[type], fRefcon[type], fTask);
	sendAsyncResult64WithOptions(ref, kIOReturnSuccess, (io_user_reference_t *)values, count,
	    kIOUserNotifyOptionCanDrop);
}

static uint64_t sweet_fb_logged;        /* selectors already logged (< 64) */

IOReturn
IOMobileFramebufferUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *args,
    __unused IOExternalMethodDispatch *dispatch, __unused OSObject *target,
    __unused void *reference)
{
	IOReturn ret = kIOReturnSuccess;
	uint64_t out[2] = { 0, 0 };
	uint32_t outCount = 0;

	switch (selector) {
	case kSweetFBGetLayerDefaultSurface:
		out[0] = sweet_surface_port_in_task(fFB->fSurface, fTask);
		outCount = 1;
		break;
	case kSweetFBSwapBegin:
		IOLockLock(fFB->fLock);
		out[0] = ++fFB->fSwapID;
		IOLockUnlock(fFB->fLock);
		outCount = 1;
		break;
	case kSweetFBSwapEnd: {
		uint8_t rec[SWEET_FB_SWAP_REC_SIZE];
		if (args->structureInputDescriptor != NULL ||
		    args->structureInputSize < SWEET_FB_SWAP_REC_SIZE) {
			ret = kIOReturnBadArgument;
			break;
		}
		memcpy(rec, args->structureInput, sizeof(rec));
		fFB->swap(rec);
		break;
	}
	case kSweetFBGetID:
		out[0] = 0;
		outCount = 1;
		break;
	case kSweetFBGetDisplaySize:
		out[0] = fFB->fLogicalW;
		out[1] = fFB->fLogicalH;
		outCount = 2;
		break;
	case kSweetFBIsMainDisplay:
		out[0] = 1;
		outCount = 1;
		break;
	case kSweetFBGetDotPitch:
		out[0] = SWEET_FB_DOT_PITCH;
		outCount = 1;
		break;
	case kSweetFBNotifications:
		if (args->scalarInputCount >= 3 && args->scalarInput[2] < SWEET_FB_NOTIFY_TYPES) {
			uint32_t type = (uint32_t)args->scalarInput[2];
			IOLockLock(fFB->fLock);
			fFunc[type] = args->scalarInput[0];
			fRefcon[type] = args->scalarInput[1];
			IOLockUnlock(fFB->fLock);
			char name[32];
			proc_selfname(name, sizeof(name));
			IOLog("SWEET FB: %s notifications type %u %s\n", name, type,
			    args->scalarInput[0] ? "on" : "off");
		}
		break;
	case kSweetFBRequestPowerChange:
		if (args->scalarInputCount >= 1) {
			bool off = args->scalarInput[0] == 0;
			IOLockLock(fFB->fLock);
			if (off != fFB->fPowerOff) {
				fFB->fPowerOff = off;
				fFB->fFadeStep = 0;
				fFB->fDirty = true;     /* on: redraw the latest frame */
			}
			IOLockUnlock(fFB->fLock);
			IOLog("SWEET FB: display %s\n", off ? "off" : "on");
		}
		break;
	case kSweetFBSwapWait:
	default:
		break;
	}

	for (uint32_t i = 0; i < args->scalarOutputCount; i++) {
		args->scalarOutput[i] = i < outCount ? out[i] : 0;
	}
	if (args->structureOutputDescriptor == NULL && args->structureOutput != NULL) {
		bzero(args->structureOutput, args->structureOutputSize);
	}
	if (selector >= 64 || !(sweet_fb_logged & (1ULL << selector))) {
		if (selector < 64) {
			sweet_fb_logged |= 1ULL << selector;
		}
		char name[32];
		proc_selfname(name, sizeof(name));
		IOLog("SWEET FB: %s sel %u in %u/%u out %u/%u -> 0x%x\n", name, selector,
		    args->scalarInputCount, args->structureInputSize,
		    args->scalarOutputCount, args->structureOutputSize, ret);
	}
	return ret;
}
#endif /* SWEET */
