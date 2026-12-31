// Copyright (c) 2026, UniXNU contributors. All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <IOKit/IOService.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <IOKit/IOLib.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSSymbol.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>
#include <kern/debug.h>

extern kmod_info_t g_kernel_kmod_info;
extern "C" void key_store_events_init(void) __asm__("__GLOBAL__sub_I_NativeKeyStoreEvents.cpp");
extern "C" IOService *native_keyevents_allocate(void);

static volatile uint8_t failedSelectors[256];

extern "C" {
volatile uint32_t native_aks_opens, native_aks_calls, native_keyevents_refused_opens;

bool native_aks_state_enabled(void)
{
    static int cached = -1;
    if (cached < 0) {
        unsigned value = 0;
        cached = PE_parse_boot_argn("aks", &value, sizeof(value)) && value == 1;
    }
    return cached == 1;
}

uint32_t native_aks_lock_state(void)
{
    return 0;
}

// macOS asks the key store about the user's own bag before it checks a password. There is no such bag here: with "not found"
// LocalAuthentication checks the password against the account (PAM/OpenDirectory). With "unlocked" it refuses every password.
int native_aks_per_user_not_found(void)
{
    return 1;
}

// A locked screen then needs the password again after it wakes.
int native_aks_soft_screen_lock(void)
{
    return 1;
}

// The seconds from the screen's off to the lock, boot-arg aks-grace: 0, the default, locks at once and -1 never.
uint32_t native_aks_grace_period(void)
{
    static uint32_t seconds;
    static bool read;
    if (!read) {
        PE_parse_boot_argn("aks-grace", &seconds, sizeof(seconds));
        seconds = seconds > 0x7fffffffU ? 0x7fffffffU : seconds;   // MobileKeyBag's "screen lock off"
        read = true;
    }
    return seconds;
}

// Off on macOS: reference keys, the component's own passcode bag and its reset.
int native_aks_ref_key_enabled(void)
{
    return 0;
}

int native_aks_keybag_enabled(void)
{
    return 0;
}

int native_aks_passcode_reset(void)
{
    return 0;
}

void native_aks_call_detail(uint32_t, uint32_t, uint64_t, int32_t)
{
}

void native_keyevents_open_refused(void)
{
    native_keyevents_refused_opens = native_keyevents_refused_opens + 1;
}

void native_aks_opened(void)
{
    native_aks_opens = native_aks_opens + 1;
    if (native_aks_opens == 1) printf("AppleKeyStore: first user client opened\n");
}

void native_aks_call(uint32_t selector, int32_t result)
{
    native_aks_calls = native_aks_calls + 1;
    if (result && selector < sizeof(failedSelectors) && !failedSelectors[selector]) {
        failedSelectors[selector] = 1;
        printf("AppleKeyStore: selector %u returned %#x\n", selector, static_cast<unsigned>(result));
    }
}

size_t native_aks_device_id(uint8_t *out, size_t capacity)
{
    IORegistryEntry *chosen = IORegistryEntry::fromPath("/chosen", gIODTPlane);
    OSData *id = chosen ? OSDynamicCast(OSData, chosen->getProperty("unique-chip-id")) : nullptr;
    size_t length = 0;
    if (id && id->getLength() >= 8 && id->getLength() <= capacity) {
        const uint8_t *bytes = static_cast<const uint8_t *>(id->getBytesNoCopy());
        bool nonzero = false;
        for (unsigned i = 0; i < id->getLength(); ++i) {
            out[i] = bytes[i];
            nonzero |= bytes[i] != 0;
        }
        if (nonzero) length = id->getLength();
    }
    OSSafeReleaseNULL(chosen);
    return length;
}

void native_key_store_start(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("offline-key-events", &enabled, sizeof(enabled)) || enabled != 1) return;
    const OSSymbol *name = OSSymbol::withCString("AppleKeyStore");
    if (!name) panic("AppleKeyStore: no class name symbol");
    const bool present = OSMetaClass::getMetaClassWithName(name) != nullptr;
    name->release();
    if (present) panic("AppleKeyStore: the kernel collection already registers the class");
    IOService *provider = IOService::getResourceService();
    if (!provider) panic("AppleKeyStore: no resource service");
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) panic("AppleKeyStore: cannot begin class registration");
    key_store_events_init();
    OSReturn status = OSMetaClass::postModLoad(handle);
    if (status != kOSReturnSuccess) panic("AppleKeyStore: class registration failed %x", status);
    IOService *service = native_keyevents_allocate();
    const char *step = !service ? "allocate" : !service->init() ? "init" : !service->attach(provider) ? "attach" :
                       !service->start(provider) ? "start" : nullptr;
    if (step) panic("AppleKeyStore: service %s failed", step);
    printf("AppleKeyStore: service started on IOResources, user client %s\n",
           native_aks_state_enabled() ? "on" : "off");
}
}
