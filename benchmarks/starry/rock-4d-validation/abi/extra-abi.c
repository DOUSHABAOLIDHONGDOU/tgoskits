#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/mount.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#ifndef SYS_fchmodat2
#define SYS_fchmodat2 452
#endif
static int failed;
#define VERIFY(c) do {errno=0; if (!(c)) {printf("FAIL %s errno=%d\n",#c,errno); failed++;} else printf("PASS %s\n",#c);} while (0)
static int mode(const char *name) { struct stat st; return stat(name,&st)<0?-1:(int)(st.st_mode&07777); }
static void context(int set) {
    int ctx = syscall(SYS_fsopen,"tmpfs",FSOPEN_CLOEXEC);
    VERIFY(ctx>=0);
    if(ctx<0)return;
    if(set) VERIFY(syscall(SYS_fsconfig,ctx,FSCONFIG_SET_STRING,"mode","0751",0)==0);
    VERIFY(syscall(SYS_fsconfig,ctx,FSCONFIG_CMD_CREATE,NULL,NULL,0)==0);
    int fd=syscall(SYS_fsmount,ctx,FSMOUNT_CLOEXEC,0);
    VERIFY(fd>=0);
    if(fd>=0) {
        int rc=syscall(SYS_move_mount,fd,"",AT_FDCWD,"mnt",MOVE_MOUNT_F_EMPTY_PATH);
        close(fd);
        VERIFY(rc==0);
        if(!rc) {printf("fsmount set=%d mode=%o\n",set,mode("mnt"));VERIFY(mode("mnt")== (set?0751:01777));VERIFY(umount2("mnt",0)==0);}
    }
    close(ctx);
}
static void transport(void) {
    int l=socket(AF_INET,SOCK_STREAM,0), c=socket(AF_INET,SOCK_STREAM,0);
    struct sockaddr_in a={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    socklen_t len=sizeof(a);
    if (bind(l,(struct sockaddr*)&a,len)||listen(l,1)||getsockname(l,(struct sockaddr*)&a,&len)) {perror("setup");exit(1);}
    struct linger z={1,0};
    VERIFY(setsockopt(l,SOL_SOCKET,SO_LINGER,&z,sizeof(z))==0);
    int val=-1;
    len=sizeof(val);
    VERIFY(getsockopt(l,SOL_SOCKET,SO_LINGER,&val,&len)==0 && val==1 && len==4);
    VERIFY(connect(c,(struct sockaddr*)&a,sizeof(a))==0);
    int s=accept4(l,NULL,NULL,SOCK_CLOEXEC);
    len=sizeof(z);z.l_onoff=0;
    VERIFY(getsockopt(s,SOL_SOCKET,SO_LINGER,&z,&len)==0 && z.l_onoff==1 && z.l_linger==0);
    close(s);
    struct pollfd p={.fd=c,.events=POLLIN};VERIFY(poll(&p,1,3000)==1);
    len=4;val=0;
    VERIFY(getsockopt(c,SOL_SOCKET,SO_ERROR,&val,&len)==0 && val==ECONNRESET);
    VERIFY(getsockopt(c,SOL_SOCKET,SO_ERROR,&val,&len)==0 && val==0);
    char b;
    VERIFY(recv(c,&b,1,MSG_DONTWAIT)==0);
    close(c);close(l);
}
int main(void) {
    char d[]="/tmp/r4extra.XXXXXX";
    if (!mkdtemp(d)||chdir(d))return 2;
    VERIFY(mkdir("mnt",0700)==0);
    int fd=open("mnt",O_PATH|O_DIRECTORY);
    VERIFY(syscall(SYS_fchmodat2,fd,"",0711,AT_EMPTY_PATH)==0 && mode("mnt")==0711);
    close(fd);
    VERIFY(symlink("mnt","link")==0);
    VERIFY(syscall(SYS_fchmodat2,AT_FDCWD,"link",0700,AT_SYMLINK_NOFOLLOW)==-1 && errno==EOPNOTSUPP);
    for(int i=0;i<2;i++) {
        int rc=mount("tmpfs","mnt","tmpfs",0,i?"mode=0751,size=1m":NULL);
        VERIFY(rc==0);
        if(!rc){printf("mount set=%d mode=%o\n",i,mode("mnt"));VERIFY(mode("mnt")== (i?0751:01777));VERIFY(umount2("mnt",0)==0);}
    }
    context(0);context(1);
    transport();
    unlink("link");rmdir("mnt");chdir("/");rmdir(d);
    printf("EXTRA_ABI_FAILURES=%d\n",failed);
    return failed!=0;
}
