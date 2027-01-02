/*
 * inject_weather_xr.c: /hakios/lib/libhakios-weather-xr.dylib, used by Weather
 * and the Astronomy wallpaper on PLZ110.
 *
 * Scrolling Weather down to the Moon/Astronomy card initializes NUNIAstronomyVistaView,
 * which sets CAMetalLayer.pixelFormat to an extended-range format (552..555: BGRA10_XR /
 * BGR10_XR / *_sRGB). QuartzCore rejects extended-range formats on the current Metal device
 * with NSException 'CAMetalLayerInvalid' ('unsupported extended range format'), aborting
 * Weather (userabort). Downgrade 552..555 to BGRA8Unorm (80) / BGRA8Unorm_sRGB (81),
 * matching MiniIOSurface.cpp's '&w3r' -> 'BGRA' fallback.
 */

#include <objc/message.h>
#include <objc/runtime.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
	HAKIOS_MTL_BGRA8_UNORM      = 80,
	HAKIOS_MTL_BGRA8_UNORM_SRGB = 81,
	HAKIOS_MTL_BGRA10_XR        = 552,
	HAKIOS_MTL_BGRA10_XR_SRGB   = 553,
	HAKIOS_MTL_BGR10_XR         = 554,
	HAKIOS_MTL_BGR10_XR_SRGB    = 555,
};

static void (*orig_set_pixel_format)(id, SEL, unsigned long) = NULL;

static unsigned long compatible_format(unsigned long fmt)
{
	if (fmt == HAKIOS_MTL_BGRA10_XR || fmt == HAKIOS_MTL_BGR10_XR) {
		return HAKIOS_MTL_BGRA8_UNORM;
	} else if (fmt == HAKIOS_MTL_BGRA10_XR_SRGB || fmt == HAKIOS_MTL_BGR10_XR_SRGB) {
		return HAKIOS_MTL_BGRA8_UNORM_SRGB;
	}
	return fmt;
}

static void hook_set_pixel_format(id self, SEL _cmd, unsigned long fmt)
{
	if (orig_set_pixel_format != NULL) {
		orig_set_pixel_format(self, _cmd, compatible_format(fmt));
	}
}

/* iOS 27 Calliope also asks for 555 directly in the star pipeline
 * and the offscreen texture. Both descriptors must agree with the
 * drawable. Leave its other attachments (notably the R8 mask) alone. */
typedef unsigned long (*getter)(id, SEL);
static getter texture_format, color_format, tile_width, tile_height;

static unsigned long texture_xr(id self, SEL sel)
{
	return compatible_format(texture_format(self, sel));
}

static unsigned long color_xr(id self, SEL sel)
{
	return compatible_format(color_format(self, sel));
}

/* Calliope requests 32x32 tiles even on its ordinary bloom pass. Let
 * Turnip choose the tile size for a pass without explicit tile storage. */
static unsigned long tile_size(id self, SEL sel)
{
	getter get = (getter)objc_msgSend;
	unsigned long size = (sel == sel_registerName("tileWidth") ? tile_width : tile_height)(self, sel);
	if (size == 32 && !get(self, sel_registerName("imageblockSampleLength")) &&
	    !get(self, sel_registerName("threadgroupMemoryLength"))) {
		return 0;
	}
	return size;
}

static void replace_getter(Method method, getter *original, getter replacement)
{
	*original = (getter)method_getImplementation(method);
	method_setImplementation(method, (IMP)replacement);
}

static void astronomy_descriptors(void)
{
	SEL format = sel_registerName("pixelFormat");
	Method texture = class_getInstanceMethod(objc_getClass("MTLTextureDescriptorInternal"), format);
	Method color = class_getInstanceMethod(objc_getClass("MTLRenderPipelineColorAttachmentDescriptorInternal"), format);
	if (texture && color) {
		replace_getter(texture, &texture_format, texture_xr);
		replace_getter(color, &color_format, color_xr);
	}
	Class pass = objc_getClass("MTLRenderPassDescriptorInternal");
	Method width = class_getInstanceMethod(pass, sel_registerName("tileWidth"));
	Method height = class_getInstanceMethod(pass, sel_registerName("tileHeight"));
	if (width && height && class_getInstanceMethod(pass, sel_registerName("imageblockSampleLength")) &&
	    class_getInstanceMethod(pass, sel_registerName("threadgroupMemoryLength"))) {
		replace_getter(width, &tile_width, tile_size);
		replace_getter(height, &tile_height, tile_size);
	}
}

__attribute__((constructor))
static void weather_xr_fix_init(void)
{
	/* AegirPoster asserts on a failed pipeline without printing the
	 * Metal error. Keep the error, without dumping frames or shaders. */
	if (getprogname() && strcmp(getprogname(), "AegirPoster") == 0) {
		setenv("NMB_LOG_STDERR", "1", 0);
		astronomy_descriptors();
	}
	Class cls = objc_getClass("CAMetalLayer");
	if (cls == Nil) {
		return;
	}
	Method m = class_getInstanceMethod(cls, sel_registerName("setPixelFormat:"));
	if (m == NULL) {
		return;
	}
	orig_set_pixel_format = (void (*)(id, SEL, unsigned long))
		method_setImplementation(m, (IMP)hook_set_pixel_format);
}
