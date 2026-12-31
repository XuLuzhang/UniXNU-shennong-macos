// Copyright (c) 2026, UniXNU contributors. All rights reserved.
// SPDX-License-Identifier: MIT
// The switch of the storage driver's parallel requests (ShengUfs, UfsSlotsSwitch.h).
//   kern.tb321fu_ufs        0 one command at a time (as ever), 1 reads in parallel, 2 writes too, each read back, 3 all in parallel
//   kern.tb321fu_ufs_check  write N: compare N rounds of 2 MiB read the old and the new way. Reads as what the last write returned
//   kern.tb321fu_ufs_spin   microseconds a wait polls before it sleeps
//   kern.tb321fu_ufs_stats  counters
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/sysctl.h>

extern int native_ufs_slots_get(void);
extern int native_ufs_slots_set(int mode);
extern int native_ufs_slots_check(int rounds);
extern int native_ufs_slots_spin(int us);
extern void native_ufs_slots_report(char *out, size_t size);

static int tb321fu_ufs SYSCTL_HANDLER_ARGS {
#pragma unused(oidp, arg1, arg2)
 int mode=native_ufs_slots_get(),changed=0;
 const int error=sysctl_io_number(req,mode,sizeof(mode),&mode,&changed);
 return error || !changed?error:native_ufs_slots_set(mode);
}
SYSCTL_PROC(_kern, OID_AUTO, tb321fu_ufs, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, NULL, 0, tb321fu_ufs, "I", "storage: 0 one at a time, 1 parallel reads, 2 proved parallel writes, 3 parallel");

static int tb321fu_ufs_check SYSCTL_HANDLER_ARGS {
#pragma unused(oidp, arg1, arg2)
 static int last=-1;
 int rounds=last,changed=0;
 const int error=sysctl_io_number(req,rounds,sizeof(rounds),&rounds,&changed);
 if(error || !changed)return error;
 return last=native_ufs_slots_check(rounds);
}
SYSCTL_PROC(_kern, OID_AUTO, tb321fu_ufs_check, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, NULL, 0, tb321fu_ufs_check, "I", "storage: rounds of the read check; reads 0 after one that passed");

static int tb321fu_ufs_spin SYSCTL_HANDLER_ARGS {
#pragma unused(oidp, arg1, arg2)
 int us=native_ufs_slots_spin(-1),changed=0;
 const int error=sysctl_io_number(req,us,sizeof(us),&us,&changed);
 if(error || !changed)return error;
 if(us<0 || us>1000)return EINVAL;
 (void)native_ufs_slots_spin(us);
 return 0;
}
SYSCTL_PROC(_kern, OID_AUTO, tb321fu_ufs_spin, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, NULL, 0, tb321fu_ufs_spin, "I", "storage: microseconds a wait polls before it sleeps");

static int tb321fu_ufs_stats SYSCTL_HANDLER_ARGS {
#pragma unused(oidp, arg1, arg2)
 char text[448];
 native_ufs_slots_report(text,sizeof(text));
 return sysctl_io_string(req,text,sizeof(text),0,NULL);
}
SYSCTL_PROC(_kern, OID_AUTO, tb321fu_ufs_stats, CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_LOCKED, NULL, 0, tb321fu_ufs_stats, "A", "storage counters");
