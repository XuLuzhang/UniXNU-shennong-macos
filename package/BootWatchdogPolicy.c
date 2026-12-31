// Copyright (c) 2026, UniXNU contributors. All rights reserved.
// SPDX-License-Identifier: MIT
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/proc.h>
#include <sys/sysproto.h>
#include <sys/fcntl.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <pexpert/pexpert.h>

// Which way up the device is held, in macOS's display degrees, -1 while not known; overridden when sensor driver is linked.
__attribute__((weak)) volatile int32_t tb321fu_motion_degrees = -1;
SYSCTL_INT(_kern, OID_AUTO, tb321fu_motion, CTLFLAG_RD | CTLFLAG_LOCKED, __DEVOLATILE(int *, &tb321fu_motion_degrees), 0, "");

// The safety timer ("autoreset") restarts the tablet into its fastboot screen unless something renews it. The computer's console did that;
// a job of macOS's own (LaunchDaemons/org.unixnu.tb321fu.awake.plist) now writes the seconds to go on here every ten minutes, so the
// tablet runs without a computer and still restarts by itself when launchd can no longer start a program. Reads as the last request.
extern uint32_t tb321fu_wdt_end_in(uint32_t seconds);
static int tb321fu_stay SYSCTL_HANDLER_ARGS {
#pragma unused(oidp, arg1, arg2)
 static int asked;
 int seconds=asked,changed=0;
 int error=sysctl_io_number(req,seconds,sizeof(seconds),&seconds,&changed);
 if(error || !changed)return error;
 if(seconds<300 || seconds>2400)return EINVAL;
 const uint32_t end=tb321fu_wdt_end_in((uint32_t)seconds);
 if(!end)return ENOTSUP;
 if(!asked)printf("tb321fu watchdog: macOS renews the deadline itself, now %u s\n",end);
 asked=seconds;
 return 0;
}
SYSCTL_PROC(_kern, OID_AUTO, tb321fu_stay, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, NULL, 0, tb321fu_stay, "I", "seconds until the safety restart");

static const char policy[] =
 "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
 "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
 "<plist version=\"1.0\"><dict><key>com.apple.watchdogd</key><true/></dict></plist>\n";
_Static_assert(sizeof(policy) - 1 <= 0x1f0, "the policy fits the 0x1f0 bytes at scratch + 0x200");

int sheng_boot_watchdog_policy(void *process, uint64_t scratch);

/* With wifi=5 the Wi-Fi interface is to be en0, the name the driver and its helper use. configd keeps the interface names in
 * NetworkInterfaces.plist, so one that gives en0 to the stand-in card is removed; configd writes a new one. */
static void forget_stand_in(proc_t p, uint64_t scratch) {
 static const char plist[]="/Library/Preferences/SystemConfiguration/NetworkInterfaces.plist", card[]="Tb321fuEthernet";
 enum{kChunk=1024, kChunks=64};
 unsigned mode=0;int32_t result=0;
 if(!PE_parse_boot_argn("wifi",&mode,sizeof(mode)) || mode<5)return;
 if(copyout(plist,scratch,sizeof(plist)))return;
 struct open_args op={.path=scratch,.flags=O_RDONLY|O_NOFOLLOW,.mode=0};
 int error=open(p,&op,&result);
 if(error) {
  printf("tb321fu wifi: no interface list to clean, error %d\n",error);
  return;
 }
 const int fd=result;
 char text[kChunk];
 size_t at=0;bool found=false;
 for(unsigned i=0;i<kChunks && !found;i++) {
  struct read_args rd={.fd=fd,.cbuf=scratch+0x200,.nbyte=kChunk};
  user_ssize_t got=0;
  if(read(p,&rd,&got) || got<=0 || got>kChunk || copyin(scratch+0x200,text,(size_t)got))break;
  for(user_ssize_t j=0;j<got && !found;j++) {
   at=text[j]==card[at]?at+1:text[j]==card[0];   /* the name's first letter occurs in it once */
   found=at==sizeof(card)-1;
  }
 }
 struct close_args cl={.fd=fd};
 (void)sys_close(p,&cl,&result);
 if(found && !(error=copyout(plist,scratch,sizeof(plist)))) {
  struct unlink_args un={.path=scratch};
  error=unlink(p,&un,&result);
 }
 printf("tb321fu wifi: the interface list %s, error %d\n",found?"named the stand-in card and is removed":"is kept",error);
}

/* disabled.plist is also where launchd keeps what the user turned on or off, Screen Sharing for one, and launchd leaves the
 * watchdog out when it writes the file. So the entry goes into the file that is there. Returns the length of the new text, or
 * 0 for a file that is not complete, too long or has the watchdog on: the policy above then takes its place. */
static size_t merge_policy(const char *old, size_t length, char *out, size_t capacity) {
 static const char dict[]="<dict>", end[]="</plist>", name[]="com.apple.watchdogd", entry[]="<key>com.apple.watchdogd</key><true/>";
 size_t at=0;bool whole=false, named=false, off=false;
 if(length+sizeof(entry)-1>capacity)return 0;
 for(size_t i=0;i<length;i++) {
  const size_t left=length-i;
  if(!at && left>=sizeof(dict)-1 && !memcmp(old+i,dict,sizeof(dict)-1))at=i+sizeof(dict)-1;
  if(left>=sizeof(end)-1 && !memcmp(old+i,end,sizeof(end)-1))whole=true;
  if(left>=sizeof(name)-1 && !memcmp(old+i,name,sizeof(name)-1))named=true;
  if(left>=sizeof(entry)-1 && !memcmp(old+i,entry,sizeof(entry)-1))off=true;
 }
 if(!at || !whole || (named && !off))return 0;
 if(off) {   /* the tablet stopped before launchd wrote the file again */
  memcpy(out,old,length);
  return length;
 }
 memcpy(out,old,at);
 memcpy(out+at,entry,sizeof(entry)-1);
 memcpy(out+at+sizeof(entry)-1,old+at,length-at);
 return length+sizeof(entry)-1;
}

enum{kPolicyChunk=1024, kPolicyBytes=8192};
static char policy_old[kPolicyBytes], policy_new[kPolicyBytes];   /* used once, before launchd */

static size_t read_policy(proc_t p, uint64_t scratch, const char *path) {
 int32_t result=0;size_t length=0;
 if(copyout(path,scratch,strlen(path)+1))return 0;
 struct open_args op={.path=scratch,.flags=O_RDONLY|O_NOFOLLOW,.mode=0};
 if(open(p,&op,&result))return 0;
 const int fd=result;
 while(length+kPolicyChunk<=kPolicyBytes) {
  struct read_args rd={.fd=fd,.cbuf=scratch+0x200,.nbyte=kPolicyChunk};
  user_ssize_t got=0;
  if(read(p,&rd,&got) || got<0 || got>kPolicyChunk || (got && copyin(scratch+0x200,policy_old+length,(size_t)got))){length=0;break;}
  if(!got)break;
  length+=(size_t)got;
 }
 struct close_args cl={.fd=fd};
 (void)sys_close(p,&cl,&result);
 return length;
}

int sheng_boot_watchdog_policy(void *process, uint64_t scratch) {
 proc_t p=process;
 forget_stand_in(p,scratch);
 int enabled=0,error=0,fd=-1;int32_t result=0;
 const char *step="disabled.plist";
 if(!PE_parse_boot_argn("disable-watchdogd",&enabled,sizeof(enabled)) || enabled!=1)return 0;
 const char *directory="/private/var/db/com.apple.xpc.launchd";
 const char *path="/private/var/db/com.apple.xpc.launchd/disabled.plist";
 size_t bytes=merge_policy(policy_old,read_policy(p,scratch,path),policy_new,sizeof(policy_new));
 const bool merged=bytes!=0;
 const char *text=merged?policy_new:policy;
 if(!merged)bytes=sizeof(policy)-1;
 if((error=copyout(directory,scratch,strlen(directory)+1)))goto done;
 struct mkdir_args md={.path=scratch,.mode=0755};
 error=mkdir(p,&md,&result);
 if(error && error!=EEXIST)goto done;
 if((error=copyout(path,scratch,strlen(path)+1)))goto done;
 struct open_args op={.path=scratch,.flags=O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,.mode=0644};
 if((error=open(p,&op,&result)))goto done;
 fd=result;
 for(size_t at=0;at<bytes;) {
  const size_t part=bytes-at<kPolicyChunk?bytes-at:kPolicyChunk;
  if((error=copyout(text+at,scratch+0x200,part)))goto done;
  struct write_args wr={.fd=fd,.cbuf=scratch+0x200,.nbyte=part};
  user_ssize_t written=0;
  if((error=write(p,&wr,&written)))goto done;
  if(written!=(user_ssize_t)part){error=EIO;goto done;}
  at+=part;
 }
 struct fchown_args owner={.fd=fd,.uid=0,.gid=0};
 if((error=fchown(p,&owner,&result)))goto done;
 struct fchmod_args mode={.fd=fd,.mode=0644};
 if((error=fchmod(p,&mode,&result)))goto done;
 struct fsync_args sync={.fd=fd};
 if((error=fsync(p,&sync,&result)))goto done;
 struct fstat64_args sa={.fd=fd,.ub=scratch+0x800};struct stat64 st={0};
 if((error=sys_fstat64(p,&sa,&result)) || (error=copyin(sa.ub,&st,sizeof(st))))goto done;
 if(st.st_uid!=0 || st.st_gid!=0 || !S_ISREG(st.st_mode) || (st.st_mode&0777)!=0644 || st.st_size!=(off_t)bytes)error=EINVAL;
 done:
 if(fd>=0){struct close_args cl={.fd=fd};int e=sys_close(p,&cl,&result);if(!error)error=e;}
 if(!error) {
  step="disabled.migrated";
  const char *marker="/private/var/db/com.apple.xpc.launchd/disabled.migrated";
  error=copyout(marker,scratch,strlen(marker)+1);
  if(!error) {
   struct open_args mark={.path=scratch,.flags=O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,.mode=0644};
   error=open(p,&mark,&result);
   if(!error){struct close_args cl={.fd=result};error=sys_close(p,&cl,&result);}
   else if(error==EEXIST)error=0;
  }
 }
 if(error)printf("tb321fu watchdogd: %s not written, error %d\n",step,error);
 else printf("tb321fu watchdogd: launch policy %s, error 0\n",merged?"added to the list":"written");
 return error;
}
