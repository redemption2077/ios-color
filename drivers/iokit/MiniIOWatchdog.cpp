/* SPDX-License-Identifier: MIT
 * 24A437 watchdogd queries the monitoring state, then records a boot stage
 * even on systems without a hardware watchdog. No MMIO, timer or reset.
 * See Osilvfe/UniXNU-fairlady runs 61-63 for the 20H392 protocol.
 */
#include "MiniDrivers.h"
#ifndef HAKIOS_KCONFIG_H
#include "../../bsd/dev/board/kconfig.h"
#endif

#if defined(__arm64e__) && CONFIG_FAIRLADY_PHONE
#define PLZ_WD_STAGE 0xfeu
#include <IOKit/IOKitKeys.h>
#include <IOKit/IOUserClient.h>
#include <kern/task.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <pexpert/pexpert.h>
#include <sys/proc.h>
#include <sys/systm.h>


static bool
watchdogCaller()
{
	/* Limit these operations to this exact 24A437 executable, even
	 * when a send right is passed to a different task. */
	static const unsigned char expected[16] = {
		0x68, 0xcf, 0xd6, 0xf4, 0xa3, 0x12, 0x3e, 0x82,
		0x85, 0x8e, 0xc8, 0x3f, 0xe0, 0xac, 0x2e, 0x3c,
	};
	unsigned char actual[16] = {};
	if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
		return false;
	proc_getexecutableuuid(current_proc(), actual, sizeof(actual));
	return !memcmp(actual, expected, sizeof(actual));
}

class PLZWatchdogClient final : public IOUserClient {
	OSDeclareDefaultStructors(PLZWatchdogClient);
public:
	IOReturn clientClose() override
	{
		if (!isInactive()) terminate();
		return kIOReturnSuccess;
	}

	IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *a,
	    IOExternalMethodDispatch *, OSObject *, void *) override
	{
		if (selector) return kIOReturnUnsupported;
		if (!a || a->scalarInputCount || !a->scalarOutput || a->scalarOutputCount != 1 ||
		    a->structureInputSize || a->structureOutputSize || a->structureInputDescriptor ||
		    a->structureOutputDescriptor || a->asyncWakePort || a->asyncReferenceCount)
			return kIOReturnBadArgument;
		if (!watchdogCaller()) return kIOReturnNotPrivileged;
		a->scalarOutput[0] = 0;  // no userspace monitoring
		return kIOReturnSuccess;
	}
};
OSDefineMetaClassAndStructors(PLZWatchdogClient, IOUserClient);

/* No Apple IOWatchdog metaclass in this kernel. Publish directly, just
 * like IONetworkStack, leaving unrelated IOKit matches untouched. */
class IOWatchdog final : public IOService {
	OSDeclareDefaultStructors(IOWatchdog);
public:
	bool start(IOService *provider) override
	{
		if (!IOService::start(provider)) return false;
		if (!setProperty(kIOUserClientClassKey, "PLZWatchdogClient") ||
		    !setProperty("IOPMUPrimary", 1ULL, 32) ||
		    !setProperty("HardwareWatchdogAvailable", false) ||
		    !setProperty("HardwarePMUAvailable", false) ||
		    !setProperty("UserspaceMonitoringEnabled", false)) {
			IOService::stop(provider);
			return false;
		}
		setName("IOWatchdog");
		registerService();
		return true;
	}

	using IOService::newUserClient;
	IOReturn newUserClient(task_t task, void *security, UInt32 type, OSDictionary *properties,
	    IOUserClient **output) override
	{
		if (!output) return kIOReturnBadArgument;
		*output = nullptr;
		if (type != 1) return kIOReturnUnsupported;
		if (task != current_task() || security != task || !watchdogCaller())
			return kIOReturnNotPrivileged;
		IOReturn rc = IOService::newUserClient(task, security, type, properties, output);
		if (rc != kIOReturnSuccess) return rc;
		return rc;
	}

	IOReturn setProperties(OSObject *properties) override
	{
		if (!watchdogCaller()) return kIOReturnNotPrivileged;
		OSDictionary *dict = OSDynamicCast(OSDictionary, properties);
		OSNumber *stage = dict && dict->getCount() == 1 ?
		    OSDynamicCast(OSNumber, dict->getObject("IOPMUBootStage")) : nullptr;
		if (!stage || stage->unsigned64BitValue() != PLZ_WD_STAGE)
			return kIOReturnUnsupported;
		if (!setProperty("IOPMUBootStage", stage)) return kIOReturnNoMemory;
		return kIOReturnSuccess;
	}
};
OSDefineMetaClassAndStructors(IOWatchdog, IOService);

void
MiniIOWatchdogStart()
{
	IOService *resources = IOService::getResourceService();
	IOWatchdog *service = OSTypeAlloc(IOWatchdog);
	if (service && resources && service->init() && service->attach(resources)) {
		if (!service->start(resources)) service->detach(resources);
	}
	OSSafeReleaseNULL(service);
}
#else
void MiniIOWatchdogStart() {}
#endif
